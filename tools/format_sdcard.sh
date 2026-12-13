#!/usr/bin/env bash
# Format a microSD card for the Pi Zero Arduino core.
#
# Layout:
#   partition 1: 256 MiB FAT32, PIZEROBOOT (Pi firmware + kernel.img)
#   partition 2: remaining space FAT32, PIZERODATA (sketch data/video)
#
# This script erases the ENTIRE selected device. It intentionally requires the
# user to type an exact confirmation containing the device name.

set -Eeuo pipefail

readonly BOOT_START_SECTOR=2048
readonly BOOT_SIZE_MIB=256
readonly SECTOR_SIZE=512
readonly BOOT_SIZE_SECTORS=$((BOOT_SIZE_MIB * 1024 * 1024 / SECTOR_SIZE))
readonly DATA_START_SECTOR=$((BOOT_START_SECTOR + BOOT_SIZE_SECTORS))

DRY_RUN=0
DEVICE=""

usage() {
    cat <<'EOF'
Usage:
  sudo ./tools/format_sdcard.sh
  sudo ./tools/format_sdcard.sh /dev/sdX
  ./tools/format_sdcard.sh --dry-run /dev/sdX

Creates two FAT32 partitions on the selected WHOLE DISK:
  1. PIZEROBOOT  256 MiB          Pi firmware, config.txt, kernel.img
  2. PIZERODATA  remaining space  sketch files and H.264 video

WARNING: every partition and all data on the selected disk will be erased.
Use /dev/sdX or /dev/mmcblkX, NOT a partition such as /dev/sdX1.

Options:
  -n, --dry-run  Validate the device and show the plan without changing it.
  -h, --help     Show this help.
EOF
}

fail() {
    printf 'Error: %s\n' "$*" >&2
    exit 1
}

while (($#)); do
    case "$1" in
        -n|--dry-run)
            DRY_RUN=1
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        --)
            shift
            while (($#)); do
                [[ -z "$DEVICE" ]] || fail "only one device may be specified"
                DEVICE="$1"
                shift
            done
            break
            ;;
        -*)
            fail "unknown option: $1 (use --help for usage)"
            ;;
        *)
            [[ -z "$DEVICE" ]] || fail "only one device may be specified"
            DEVICE="$1"
            ;;
    esac
    shift
done

for command_name in lsblk findmnt sfdisk mkfs.vfat umount readlink; do
    command -v "$command_name" >/dev/null 2>&1 || \
        fail "required command not found: $command_name"
done

if (( ! DRY_RUN )) && (( EUID != 0 )); then
    fail "formatting requires root; rerun with sudo (or use --dry-run)"
fi

if [[ -z "$DEVICE" ]]; then
    printf '\nWhole-disk devices detected on this computer:\n\n'
    lsblk -dp -o NAME,SIZE,MODEL,TRAN,RM,TYPE
    printf '\nThe card is usually /dev/sdX or /dev/mmcblkX.\n'
    printf 'Do NOT select a partition (for example /dev/sdX1).\n'
    read -r -p 'Device to erase (or q to quit): ' DEVICE
    [[ "$DEVICE" != "q" && "$DEVICE" != "Q" ]] || exit 0
fi

[[ -n "$DEVICE" ]] || fail "no device specified"
[[ "$DEVICE" == /dev/* ]] || fail "use a full /dev/... device path"
[[ -b "$DEVICE" ]] || fail "$DEVICE is not a block device"
DEVICE=$(readlink -f "$DEVICE")

DEVICE_TYPE=$(lsblk -dn -o TYPE "$DEVICE")
[[ "$DEVICE_TYPE" == "disk" ]] || \
    fail "$DEVICE is not a whole disk (type: ${DEVICE_TYPE:-unknown})"

# Never format the disk that backs the running system's root filesystem,
# including setups using partition stacks such as LVM.
ROOT_SOURCE=$(findmnt -rn -o SOURCE /)
ROOT_SOURCE=${ROOT_SOURCE%%\[*} # Strip a Btrfs subvolume suffix such as [/@].
if [[ "$ROOT_SOURCE" == /dev/* ]]; then
    while IFS= read -r ROOT_ANCESTOR; do
        [[ "$ROOT_ANCESTOR" != "$DEVICE" ]] || \
            fail "$DEVICE contains the running system's root filesystem"
    done < <(lsblk -srnpo NAME "$ROOT_SOURCE")
fi

DEVICE_SIZE=$(lsblk -bdn -o SIZE "$DEVICE")
[[ "$DEVICE_SIZE" =~ ^[0-9]+$ ]] || fail "could not determine device size"
(( DEVICE_SIZE > (BOOT_SIZE_MIB + 64) * 1024 * 1024 )) || \
    fail "$DEVICE is too small for the two-partition layout"

PARTITION_SUFFIX=""
[[ "$DEVICE" =~ [0-9]$ ]] && PARTITION_SUFFIX="p"
BOOT_PARTITION="${DEVICE}${PARTITION_SUFFIX}1"
DATA_PARTITION="${DEVICE}${PARTITION_SUFFIX}2"

printf '\nSelected disk:\n\n'
lsblk -p -o NAME,SIZE,FSTYPE,LABEL,MOUNTPOINTS "$DEVICE"
printf '\nPlanned layout (the current contents will be destroyed):\n'
printf '  %-20s %-12s %s\n' "$BOOT_PARTITION" '256 MiB' 'FAT32, label PIZEROBOOT'
printf '  %-20s %-12s %s\n' "$DATA_PARTITION" 'remaining' 'FAT32, label PIZERODATA'

if (( DRY_RUN )); then
    cat <<EOF

Dry run only; no changes were made.
The real run would unmount filesystems on $DEVICE, write this MBR layout,
and run:
  mkfs.vfat -F 32 -n PIZEROBOOT $BOOT_PARTITION
  mkfs.vfat -F 32 -n PIZERODATA $DATA_PARTITION
EOF
    exit 0
fi

printf '\nWARNING: ALL DATA ON %s WILL BE PERMANENTLY ERASED.\n' "$DEVICE"
printf 'Make sure this is the SD card, not a computer or backup disk.\n'
read -r -p "Type exactly 'ERASE $DEVICE' to continue: " CONFIRMATION
[[ "$CONFIRMATION" == "ERASE $DEVICE" ]] || fail "confirmation did not match; nothing was changed"

# Unmount every mounted child before replacing the partition table. This also
# handles desktops that auto-mounted the card when it was inserted.
while IFS= read -r CHILD; do
    [[ "$CHILD" != "$DEVICE" ]] || continue
    while IFS= read -r MOUNTPOINT; do
        [[ -n "$MOUNTPOINT" ]] || continue
        printf 'Unmounting %s from %s\n' "$CHILD" "$MOUNTPOINT"
        umount -- "$MOUNTPOINT"
    done < <(findmnt -rn -S "$CHILD" -o TARGET)
done < <(lsblk -nrpo NAME "$DEVICE")

printf '\nWriting the new partition table...\n'
sfdisk --wipe always --wipe-partitions always "$DEVICE" <<EOF
label: dos
unit: sectors
start=$BOOT_START_SECTOR, size=$BOOT_SIZE_SECTORS, type=c, bootable
start=$DATA_START_SECTOR, type=c
EOF

if command -v partprobe >/dev/null 2>&1; then
    partprobe "$DEVICE"
fi
if command -v udevadm >/dev/null 2>&1; then
    udevadm settle
fi

# Device-manager latency varies, so wait briefly for both partition nodes.
for ((ATTEMPT = 0; ATTEMPT < 20; ATTEMPT++)); do
    [[ -b "$BOOT_PARTITION" && -b "$DATA_PARTITION" ]] && break
    sleep 0.25
done
[[ -b "$BOOT_PARTITION" && -b "$DATA_PARTITION" ]] || \
    fail "partition devices did not appear; reinsert the card before formatting them manually"

printf 'Formatting %s as PIZEROBOOT...\n' "$BOOT_PARTITION"
mkfs.vfat -F 32 -n PIZEROBOOT "$BOOT_PARTITION"
printf 'Formatting %s as PIZERODATA...\n' "$DATA_PARTITION"
mkfs.vfat -F 32 -n PIZERODATA "$DATA_PARTITION"
sync

cat <<'EOF'

SD card formatted successfully.

Next steps:
  1. Open/mount PIZEROBOOT and copy bootcode.bin, start.elf, fixup.dat,
     and this project's sdcard/config.txt onto it.
  2. Use Arduino Upload to add kernel.img to PIZEROBOOT.
  3. Put optional sketch data on PIZERODATA. The VideoPlayback example
     expects test.h264 in its root directory.
  4. Safely eject the card before moving it to the Pi Zero.
EOF
