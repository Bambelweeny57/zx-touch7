# zx-touch7

**A ZX Spectrum 48K / 128K emulator on a 7" touch screen, with an on-screen keyboard and real AY sound.**

> Work in progress: just started (2026-12-26). The board has been checked; no firmware yet.

## The idea

A Waveshare [ESP32-S3-Touch-LCD-7](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-7) runs a Spectrum emulator written from scratch for this project:

- **Z80 core** and the Spectrum's ULA timing, so games run at the real speed: 50 frames a second.
- **48K and 128K** machines, with the 128's memory paging and its **AY-3-8912** sound chip.
- **800 x 480 screen:** the Spectrum's 256 x 192 picture and border scaled up, with room left for a **touch keyboard** laid out like the real rubber keys.
- **Sound** through a PCM5102 I2S DAC board (the board itself has no audio): the beeper and the AY mixed together.
- Games loaded from the SD card.

The 48K and 128K ROMs are included, unmodified, as a C header: Amstrad, who own the copyright, allow them to be distributed with emulators.

## Hardware

| | |
|---|---|
| Board | Waveshare ESP32-S3-Touch-LCD-7 V1.2 (ESP32-S3-WROOM-1-N16R8: 16 MB flash, 8 MB PSRAM) |
| Screen | 800 x 480 RGB565 parallel panel (ST7262), GT911 capacitive touch |
| Sound | PCM5102 I2S DAC board, wired to the UART2 header and the Sensor AD connector |
| Storage | microSD card (SPI) |

### DAC wiring

The DAC uses pins that are free once the board's UART1 / UART2 switch is set to **UART2**: GPIO 43 and 44 then go to the UART2 header instead of the CH343 serial chip.

| PCM5102 | Board |
|---|---|
| VIN | UART2 header 3V3 |
| GND | UART2 header GND |
| SCK | GND (or the DAC's own SCK jumper) |
| BCK | UART2 header RXD (GPIO 44) |
| LCK | UART2 header TXD (GPIO 43) |
| DIN | Sensor AD connector AD (GPIO 6) |

DAC settings: FLT low, DEMP low, XSMT high, FMT low (I2S).

With the switch on UART2 the board is flashed and its console read over the **USB** socket (the ESP32's own USB).

## Building

PlatformIO with ESP-IDF 5.2.1:

```sh
pio run
pio run -t upload --upload-port COMx
```

## Licence

MIT, see [LICENSE](LICENSE), for our own code. The ZX Spectrum ROMs are © Amstrad, included unmodified with their permission, and are not covered by the MIT licence.
