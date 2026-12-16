# SD-card boot files

- `config.txt` tells the Pi firmware to load `kernel.img` and keeps clocks fixed with
  `force_turbo=1`.
- `kernel.img` is a prebuilt first-boot image compiled from `first_boot.ino` and the current core.
  It blinks the on-board activity LED, prints a banner over USB serial, and keeps the default USB
  upload service responsive.
- `first_boot.ino` is the source for the bundled image.

`tools/format_sdcard.sh` installs `config.txt` and `kernel.img` onto `PIZEROBOOT` and verifies the
copies with `cmp`. Raspberry Pi firmware (`bootcode.bin`, `start.elf`, and `fixup.dat`) is not
bundled and must still be downloaded as described in the documentation.

After booting the bundled image, select **Tools → Upload Method → USB (verified)** and upload your
own sketch. The uploaded kernel is verified, the previous one is preserved as `kernel.img.bak`, and
the Pi resets automatically.

## Rebuild the first-boot image

Compile `first_boot.ino` for **Raspberry Pi Zero** with the current core, then replace
`sdcard/kernel.img` with the generated `kernel.img`. Rebuild this file whenever core runtime or USB
upload changes need to reach newly formatted cards; otherwise new cards will boot the older bundled
image while subsequent uploads still use the newer core.
