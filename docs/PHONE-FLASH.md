# Flashing the custom firmware from the phone

Added 7 December 2026 (Q58). Written, unit-tested against a simulated ROM bootloader, **not run on the unit and not compiled into the app here** (no Android SDK in this environment).

## What it does

The Unit tab has a **Firmware** section. It does the same job as `tools\fw\flash_app.ps1` up to and including the verify step: it writes one image to **ota_1 at 0x7F0000** over a USB-C to USB-C cable and checks it against the image's MD5. The phone is the USB host; the unit's ESP32-S3 built-in USB-Serial/JTAG port (VID 0x303A, PID 0x1001) is the device.

**What it writes:** ota_1 (0x7F0000 onwards, at most 8,192,000 bytes), nothing else. The address is a private constant in `Flasher.kt`; no function takes one, and a test fails if any other address-like constant appears in the flash code.

**Chip registers it also writes (not flash):** after connecting, it turns off the ESP32-S3's RTC watchdog and sets the super watchdog to feed itself, as esptool does over USB-Serial/JTAG; without this the chip can restart part-way through a write. Before the final reset it clears the RTC "force download boot" bit so the unit starts its firmware rather than the loader. These are RAM-side RTC registers and are reset by the restart.

**What it never writes:** otadata, the bootloader, the partition table, ota_0 (the stock firmware), nvs, phy_init, coredump. The firmware on the unit is unchanged by this work.

**What it does not do:** switch otadata. If the unit currently starts the stock firmware, writing ota_1 is harmless: the unit keeps starting stock, and the app says so. Making the unit start ota_1 is still the PC's job (`tools\fw\flash_app.ps1` writes a new otadata after you type yes, from a copy of the unit's own).

## Steps

1. Build `app.bin` on the PC (`make fw-build`, `build\fw\app.bin`) and get it onto the phone (cable, cloud drive, anything the file picker can see).
2. Some phones (Oppo, OnePlus, Realme) need **OTG connection** turned on in Settings first.
3. Connect the phone to the unit's USB-C socket with a USB-C to USB-C cable. Android may offer to open the app; either way, open the app, Unit tab, **Firmware**.
4. **Choose app.bin.** The app checks the file without touching the unit and shows its size and share of ota_1, version stamp, build time and SHA-256 prefix. A file that does not start with 0xE9, is bigger than ota_1, or is built for another chip is refused here.
5. **Flash to ota_1**, type `yes`. Allow USB access when Android asks. The unit's screen goes dark while it is in download mode.
6. The bar counts 1 KB blocks. At the end the app asks the unit for the MD5 of what it wrote; only a match counts as success. The unit then restarts. The app's Bluetooth link drops and reconnects on its own.
7. To run the new image, switch otadata on the PC with `tools\fw\flash_app.ps1` (it skips the write when ota_1 is already selected, and checks its own copy of the otadata first).

## Going back to stock

Unchanged: `tools\fw\restore_stock.ps1` on the PC. The phone cannot do it (that needs a write to otadata, which this code never does).

If a flash fails or is stopped part-way, ota_1 may be partly written. That is harmless while otadata selects stock; flash again before switching.

## Why USB and not Bluetooth

See Q58. A BLE update would write over stock ota_0 and put flash-write code in the firmware, breaking Q29's guarantee that the firmware cannot modify flash.

## Not verified

- Nothing has run on hardware. The ROM protocol is implemented from Espressif's public serial-protocol and boot-mode documentation and tested only against a fake ROM written by the same hand, so a misreading would be shared by both.
- **First run on the unit, 8 December 2026:** Daniel flashed `2c303cc` (1,416,128 bytes, the image already on the unit) from a Samsung phone over USB-C to C. The app reported done, so the MD5 after writing matched, and the unit restarted on its own. That settles, on this unit: the USB-Serial/JTAG entry sequence, the ROM's replies as parsed, the 20-byte FLASH_BEGIN, the chip check, the watchdog writes, and that the port does not re-enumerate on entry. Not yet seen: a flash of a *different* image followed by checking the new version runs, and the cancel and failure paths on hardware.
- Protocol points that were open before the first run (now settled by it, see above): the exact DTR/RTS entry sequence for the USB-Serial/JTAG port (`UsbJtagReset.kt`); the length of the ROM's status field on the S3 (the code accepts 2 or 4 bytes); the S3 ROM's reading of FLASH_BEGIN's fifth word (sent as 0) and of the erase size; the chip check (READ_REG 0x40001000 must read 9); whether the unit re-enumerates on reset (the port reports a clear error if it does).
