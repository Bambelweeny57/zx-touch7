# zx-touch7 – working notes for Claude

A **ZX Spectrum 48K / 128K emulator** on a **Waveshare ESP32-S3-Touch-LCD-7**, with an on-screen
touch keyboard, AY emulation and a PCM5102 I2S DAC. Started 2026-12-26. The user's general
preferences, machines and workflow (branch + compare link, commit only when asked, tell before
flashing) are in `~/.claude/CLAUDE.md`.

The user's rules for this project (2026-12-26): **write the emulator ourselves**, only referencing
other emulators and docs (no copied cores). **Legit ROMs only**: the user supplies the ROM header
file themselves. It **is** committed (user, 2026-12-26: Amstrad allows the Spectrum ROMs to be
distributed with emulators) on two conditions: the ROM data is never modified (patch behaviour in
the emulator, not in the bytes), and a comment at the top of the file says so, with Amstrad's
copyright and permission. It is `src/roms/roms.h` (ROM48, ROM128_0, ROM128_1, CRC32s checked
2026-12-26: ddee531f, e76799d2, b96a36be). A top-level `roms/` and `*.rom` files stay git-ignored.
If the S3 turned out not to be good enough, the fallback was a Mega Drive emulator on the 4.3"
ESP32-P4; the S3 7" was checked and looks fine for the Spectrum.

Related repos: `D:\Github\Repos\vgm-soundcard` (AY / SSG code, I2S output, the touch28 LVGL player
on a Waveshare 2.8" board: reuse what fits, e.g. its SSG emulation and `output`), TouchDuino
(`D:\Github\Repos\esp32-touchduino`: tape loading, ZX file formats).

## Board (checked 2026-12-26 against the V1.2 schematic)
- Module ESP32-S3-WROOM-1-N16R8: ESP32-S3 rev v0.2, 40 MHz crystal, MAC e8:f6:0a:a1:a8:f4,
  16 MB quad flash (maker 0x46, device 0x4018: not the XMC chip vgm-soundcard needed a bootloader
  fix for), 8 MB octal PSRAM (GPIO 35-37 belong to it).
- Shipped with Waveshare's Arduino factory demo (Wi-Fi attempt, I2C scan). Restore it from
  Waveshare's repo if wanted. Nothing of ours flashed yet.
- LCD: 800 x 480 RGB565, ST7262, parallel RGB: VSYNC 3, HSYNC 46, DE 5, PCLK 7, data on
  0, 1, 2, 10, 14, 17, 18, 21, 38, 39, 40, 41, 42, 45, 47, 48 (map the colour bits from Waveshare's
  demo). Wiki: PCLK 21 MHz gives ~41 fps; we want 50 Hz to match the Spectrum.
- Touch: GT911 on I2C SDA 8 / SCL 9, address 0x5D, IRQ GPIO 4.
- CH422G I/O expander on the same I2C (answers at 0x20-0x27 and 0x30-0x3F):
  EXIO1 CTP_RST, EXIO2 DISP (backlight), EXIO3 LCD_RST, EXIO4 SD_CS, **EXIO5 USB_SEL**,
  EXIO6 LCD_VDD_EN.
- **EXIO5 / USB_SEL** drives an FSUSB42 that switches GPIO 19/20 between the "USB" socket and the
  TJA1051 CAN chip. 10k pull-down: low = USB, the default. The factory demo sets it high (CAN),
  which is why Windows saw the native USB only briefly (as COM14) and then lost it. **Our
  firmware must keep EXIO5 low.**
- SD: SPI MOSI 11, SCK 12, MISO 13, CS on EXIO4.
- RS485 on GPIO 15/16. Sensor AD connector J8: 3V3, AD = GPIO 6, GND.
- Sockets: "UART1" USB-C = CH343P (COM15 here); "USB" USB-C = the ESP32's own USB via the FSUSB42.
- UART1 / UART2 slide switch: another FSUSB42 sends GPIO 43 (TXD0, via 499 R R107) and GPIO 44
  (RXD0) either to the CH343 or to the UART2 header H3 (3V3, GND, RXD, TXD).
- No audio on the board. CS8501 battery charger.

## DAC (PCM5102, agreed 2026-12-26)
BCK -> GPIO 44 (UART2 RXD), LCK -> GPIO 43 (UART2 TXD), DIN -> GPIO 6 (Sensor AD), VIN / GND from
the UART2 header, SCK to GND. Switch on UART2, so flashing and the console go over the "USB" socket
(native USB Serial/JTAG, EXIO5 low). Pads: FLT L, DEMP L, XSMT H, FMT L. 44.1 or 48 kHz.
Until our firmware runs, the native USB disappears after boot: flash over UART1 (switch on UART1)
for the first time, or hold BOOT and tap RESET to keep it in the ROM loader.

## Build
PlatformIO + ESP-IDF 5.2.1 (espressif32@6.6.0), as vgm-soundcard and TouchDuino. Run pio from
PowerShell. Tell the user before every upload.

## Plan
- [ ] Display: EXIO5 low, backlight and panel on, 800 x 480 RGB, measure the frame rate (aim 50 Hz)
- [ ] I2S test tone through the PCM5102
- [ ] Z80 core (our own; test with ZEXDOC / ZEXALL and FUSE's test suite as references) + 48K
      machine: ULA, contended memory, interrupts, picture and border at 50 Hz
- [ ] Touch keyboard (GT911)
- [ ] 128K: paging, AY-3-8912 (from vgm-soundcard's SSG), beeper + AY mixed to I2S
- [ ] Load games from SD (.tap / .tzx / .z80 / .sna)

## Folders
- `images/`: the user's photos for Claude to look at. Git-ignored (location data).
- `docs/waveshare/`: Waveshare's schematic and demo code, git-ignored (not ours to publish).
