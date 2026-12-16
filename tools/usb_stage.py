#!/usr/bin/env python3
"""Upload a kernel over USB CDC, verify it, and activate it as kernel.img.

The default core service stages 0:/kernel.img.new, verifies its SD read-back,
preserves the old kernel as kernel.img.bak, and activates the new file. After
reporting success, the Pi resets automatically into the new kernel.
"""

import argparse
from pathlib import Path
import struct
import sys
import time
import zlib

try:
    import serial
except ImportError:
    serial = None

CHUNK_SIZE = 512
MAX_KERNEL_SIZE = 1024 * 1024
FRAME_HEADER = struct.Struct("<2sBBIH")  # magic, type, reserved, sequence, length
FRAME_DATA = ord("D")
FRAME_FINISH = ord("F")
FRAME_CANCEL = ord("C")


class StageError(RuntimeError):
    pass


class ResponseTimeout(StageError):
    pass


class ChunkRejected(StageError):
    pass


def make_frame(sequence, payload=b"", frame_type=FRAME_DATA):
    """Build one checked protocol frame."""
    if len(payload) > CHUNK_SIZE:
        raise ValueError("payload exceeds the device chunk capacity")
    header = FRAME_HEADER.pack(b"PZ", frame_type, 0, sequence, len(payload))
    crc = zlib.crc32(header[2:] + payload) & 0xFFFFFFFF
    return header + payload + struct.pack("<I", crc)


class LineReader:
    def __init__(self, connection):
        self.connection = connection
        self.buffer = bytearray()

    def read_line(self, timeout):
        deadline = time.monotonic() + timeout
        while True:
            newline = self.buffer.find(b"\n")
            if newline >= 0:
                raw = bytes(self.buffer[:newline])
                del self.buffer[: newline + 1]
                return raw.rstrip(b"\r").decode("ascii", errors="replace")

            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise ResponseTimeout("timed out waiting for the Pi Zero")
            self.connection.timeout = min(0.2, remaining)
            waiting = self.connection.in_waiting
            data = self.connection.read(waiting if waiting else 1)
            if data:
                self.buffer.extend(data)


def wait_for(reader, prefixes, timeout, verbose=False):
    """Wait for a selected device response, surfacing fatal device errors."""
    deadline = time.monotonic() + timeout
    while True:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise ResponseTimeout("timed out waiting for the Pi Zero")
        text = reader.read_line(remaining).strip()
        if not text:
            continue
        if text.startswith("PIZERO_ERROR"):
            raise StageError("device reported: " + text)
        if any(text.startswith(prefix) for prefix in prefixes):
            return text
        if verbose or not text.startswith("PIZERO_"):
            print("device: " + text, file=sys.stderr)


def send_cancel(connection):
    """Best-effort cancellation in both binary receive and command modes."""
    try:
        # Do not append a newline: the daemon deliberately leaves ordinary
        # serial bytes for the sketch, so a trailing newline would sit ahead of
        # the following PIZERO_STAGE command and prevent prefix detection.
        connection.write(make_frame(0, frame_type=FRAME_CANCEL))
    except Exception:
        pass


def wait_for_ack(reader, sequence, timeout, verbose):
    deadline = time.monotonic() + timeout
    while True:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise ResponseTimeout(f"timed out waiting for ACK of chunk {sequence}")
        response = wait_for(
            reader, ("PIZERO_ACK", "PIZERO_NACK"), remaining, verbose
        )
        fields = response.split()
        response_sequence = int(fields[1], 10)
        if fields[0] == "PIZERO_NACK":
            reason = fields[2] if len(fields) > 2 else "rejected"
            raise ChunkRejected(f"chunk {sequence} rejected: {reason}")
        if response_sequence == sequence:
            return
        if response_sequence > sequence:
            raise StageError(
                f"device ACK sequence {response_sequence}, expected {sequence}"
            )
        # An older duplicate ACK is harmless; keep waiting for the current one.


def transfer(connection, data, timeout, retries, verbose):
    size = len(data)
    expected_crc = zlib.crc32(data) & 0xFFFFFFFF

    # Recover from an interrupted earlier transfer without touching kernel.img.
    # USB CDC transmits queued writes automatically; flush()/tcdrain can block
    # indefinitely when a busy device is temporarily not draining its endpoint.
    connection.reset_output_buffer()
    send_cancel(connection)
    time.sleep(0.15)
    connection.reset_input_buffer()
    reader = LineReader(connection)

    command = f"PIZERO_STAGE {size} {expected_crc:08x}\n".encode("ascii")
    ready = None
    for attempt in range(retries + 1):
        connection.write(command)
        try:
            ready = wait_for(reader, ("PIZERO_READY",), timeout, verbose)
            break
        except ResponseTimeout:
            if attempt == retries:
                raise StageError(
                    "Pi did not enter upload mode. Is a responsive sketch with "
                    "the core USB upload service running, and is the correct "
                    "serial port selected?"
                )
            print(f"No ready response; retrying handshake ({attempt + 1}/{retries})...")
    fields = ready.split()
    if len(fields) != 2 or int(fields[1], 10) < CHUNK_SIZE:
        raise StageError("device does not support the required 512-byte chunks")

    sequence = 0
    print(
        f"Staging {size} bytes to 0:/kernel.img.new "
        f"(CRC-32 {expected_crc:08x})"
    )
    for offset in range(0, size, CHUNK_SIZE):
        payload = data[offset : offset + CHUNK_SIZE]
        frame = make_frame(sequence, payload)
        for attempt in range(retries + 1):
            try:
                connection.write(frame)
                wait_for_ack(reader, sequence, timeout, verbose)
                break
            except (ResponseTimeout, ChunkRejected) as error:
                if attempt == retries:
                    raise StageError(str(error))
                print(
                    f"\nRetrying chunk {sequence} after {error} "
                    f"({attempt + 1}/{retries})...",
                    file=sys.stderr,
                )

        completed = offset + len(payload)
        if completed == size or sequence % 16 == 0:
            print(f"\rSent {completed}/{size} bytes ({completed * 100 / size:.1f}%)", end="")
        sequence += 1
    print()

    # Finish is a binary frame because the device remains in binary receive mode
    # until it has closed and verified the staged file.
    connection.write(make_frame(sequence, frame_type=FRAME_FINISH))
    result = wait_for(
        reader,
        ("PIZERO_ACTIVATED", "PIZERO_VERIFIED", "PIZERO_MISMATCH"),
        60.0,
        verbose,
    )
    fields = result.split()
    if len(fields) != 3:
        raise StageError("malformed verification response: " + result)
    device_size = int(fields[1], 10)
    device_crc = int(fields[2], 16)

    if fields[0] == "PIZERO_MISMATCH":
        raise StageError(
            "SD read-back mismatch: "
            f"device size={device_size}, CRC-32={device_crc:08x}; "
            f"computer size={size}, CRC-32={expected_crc:08x}"
        )
    if device_size != size or device_crc != expected_crc:
        raise StageError(
            "verification values differ from the computer file: "
            f"device size={device_size}, CRC-32={device_crc:08x}; "
            f"computer size={size}, CRC-32={expected_crc:08x}"
        )

    print(f"Verified SD read-back: {device_size} bytes, CRC-32 {device_crc:08x}")
    if fields[0] == "PIZERO_ACTIVATED":
        print("Activated 0:/kernel.img; previous kernel saved as 0:/kernel.img.bak")
        print("USB upload complete. The Pi is resetting into the new kernel.")
    else:
        # Compatibility with the earlier opt-in staging-only receiver.
        print("Created 0:/kernel.img.new (legacy staging-only core; not activated).")
        print("Legacy transfer complete; activate the verified file manually before rebooting.")


def parse_args(argv):
    parser = argparse.ArgumentParser(
        description=(
            "Upload over USB serial, verify the SD read-back, preserve the old "
            "kernel as kernel.img.bak, and activate the new kernel.img."
        )
    )
    parser.add_argument("kernel", type=Path, help="compiled kernel.img to stage")
    parser.add_argument(
        "-p", "--port", required=True, help="Pi Zero USB serial port, e.g. /dev/ttyACM0"
    )
    parser.add_argument(
        "--timeout", type=float, default=8.0, help="response timeout in seconds (default: 8)"
    )
    parser.add_argument(
        "--retries", type=int, default=4, help="retries after the first attempt (default: 4)"
    )
    parser.add_argument("-v", "--verbose", action="store_true", help="show device messages")
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_args(argv)
    if serial is None:
        print(
            "pyserial is required. Install python3-serial (Debian/Ubuntu), "
            "python-pyserial (Arch), or pyserial in a Python virtual environment.",
            file=sys.stderr,
        )
        return 2
    if args.timeout <= 0 or args.retries < 0:
        print("timeout must be positive and retries cannot be negative", file=sys.stderr)
        return 2
    if not args.kernel.is_file():
        print(f"Not a file: {args.kernel}", file=sys.stderr)
        return 2

    data = args.kernel.read_bytes()
    if not data or len(data) > MAX_KERNEL_SIZE:
        print(
            f"Kernel must contain 1 to {MAX_KERNEL_SIZE} bytes; got {len(data)}",
            file=sys.stderr,
        )
        return 2

    connection = None
    try:
        connection = serial.Serial(
            port=args.port, baudrate=115200, timeout=0.2, write_timeout=30
        )
        transfer(connection, data, args.timeout, args.retries, args.verbose)
        return 0
    except KeyboardInterrupt:
        print("\nCancelled by user. Check card status before rebooting.", file=sys.stderr)
        if connection is not None:
            send_cancel(connection)
        return 130
    except serial.SerialException as error:
        print(f"Serial error: {error}", file=sys.stderr)
        print(
            "The Pi is not draining USB CDC. Confirm that the kernel currently "
            "running on the Pi contains the USB service; the newly compiled "
            "kernel does not run until it has been uploaded and booted.",
            file=sys.stderr,
        )
        if connection is not None:
            send_cancel(connection)
        return 1
    except (StageError, OSError, ValueError) as error:
        print(f"USB upload failed: {error}", file=sys.stderr)
        print(
            "Upload did not complete. If activation had begun, check "
            "kernel.img and kernel.img.bak before rebooting.",
            file=sys.stderr,
        )
        if connection is not None:
            send_cancel(connection)
        return 1
    finally:
        if connection is not None:
            connection.close()


if __name__ == "__main__":
    raise SystemExit(main())
