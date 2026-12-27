![zx-touch7: a ZX Spectrum 48K / 128K emulator on a 7" ESP32-S3 touch screen](docs/banner.png)

# zx-touch7

A ZX Spectrum 48K and 128K emulator for the Waveshare [ESP32-S3-Touch-LCD-7](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-7), with touch keyboards, an on-screen joystick, AY sound and games from an SD card. The emulator is written from scratch for this project: no code is copied from other emulators.

It works, and plays both 48K and 128K games at full speed. Support for real joysticks is planned.

| | |
|---|---|
| ![D.N.A. Warrior with the on-screen joystick](docs/dna-warrior.png) | ![Marauder's loading screen](docs/marauder.png) |
| D.N.A. Warrior (128K) with the on-screen joystick | Marauder (128K) loading from a `.tzx` tape |
| ![Manic Miner](docs/manic-miner.png) | ![The menu bar over a game](docs/menu.png) |
| Manic Miner (48K) | The menu bar, a tap away in any game |
| ![The 48K keyboard](docs/keyboard-48k.png) | ![The +2 keyboard](docs/keyboard-plus2.png) |
| The 48K's keyboard | The +2's keyboard, on the 128K |

## Features

- **48K and 128K Spectrums** with contended memory and the 128's memory paging. The 50.08 Hz screen refresh matches a real 48K, so movement is smooth.
- **Sound:** the beeper and the 128's AY-3-8912, mixed and played through a PCM5102 DAC, in stereo (A-B-C or A-C-B) or mono.
- **Two touch keyboards:** the 48K's 40 keys with all their keywords, or the grey +2's 58 keys when the 128K is running.
- **On-screen joystick:** Kempston, Sinclair 1 and 2, Cursor or your own choice of keys, on either side of the screen, with auto fire at 5 to 25 shots a second.
- **Tapes:** `.tap` and `.tzx`, loaded fast or at the real speed with the loading sounds. The tape starts and stops by itself.
- **Snapshots:** `.sna` and `.z80`, 48K and 128K.

## Using it

Put your games on a FAT32 microSD card, in any folders you like. If the card has a `games` folder, the Games page starts there. No games are included.

Tap the picture to bring down the menu bar (with the joystick on, tap the middle of the screen):

| Button | |
|---|---|
| Games | Choose a tape or snapshot from the SD card |
| Keyboard | Show the keyboard. Tap the picture to hide it again |
| Joystick | Turn the on-screen joystick on or off |
| Settings | Machine, volume, stereo, tape speed, joystick type, auto fire and more |
| Reset | Reset the Spectrum. It asks first |

- **Tapes** load on the machine chosen in Settings, so choose 128K before loading a 128K game. On the 48K, `LOAD ""` is typed for you. On the 128K, press ENTER on the menu's Tape Loader.
- **Snapshots** switch to the right machine by themselves.
- **Shift keys:** tap CAPS SHIFT or SYMBOL SHIFT, then the other key; there is no need to hold it. On the 48K, CAPS then SYMBOL gives E mode.
- **Kempston games** often look for the joystick only once, when they start, so turn it on before loading.

![The Settings page](docs/settings.png)

Settings are saved on the SD card, in `zx-touch7.cfg`.

### Not supported

- The +2A and +3 (their extra memory paging and disks)
- `.tzx` files with CSW or generalized data blocks

## Hardware

| | |
|---|---|
| Board | Waveshare ESP32-S3-Touch-LCD-7 V1.2 (ESP32-S3-WROOM-1-N16R8: 16 MB flash, 8 MB PSRAM) |
| Screen | 800 x 480 RGB565 parallel panel (ST7262), GT911 capacitive touch |
| Sound | PCM5102 I2S DAC board, wired to the UART2 header and the Sensor AD connector |
| Storage | microSD card, FAT32 |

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

Install [PlatformIO](https://platformio.org); it fetches ESP-IDF 5.2.1 by itself. Then, with the board's port in place of COMx:

```sh
pio run
pio run -t upload --upload-port COMx
```

## Testing

The emulator is plain C and is also tested on a PC. These need Python and the [Zig](https://ziglang.org) compiler, with its path in the `ZIG` environment variable:

```sh
python test/z80/run.py        # FUSE's tests, SingleStepTests, ZEXDOC and ZEXALL (downloads 1.4 GB)
python test/spectrum/run.py   # the machines, tapes, snapshots and sound
python test/keyboard/run.py
python test/menu/run.py
python test/joystick/run.py
```

`tools/link.py` controls a running board from the PC over the USB socket: it loads games, presses keys, reads memory and takes screenshots. The pictures on this page were made with it. The commands are listed at the top of the file. It needs pyserial, and the port in the `PORT` environment variable.

## Licence

MIT, see [LICENSE](LICENSE), for our own code. The ZX Spectrum ROMs are © Amstrad, included unmodified with their permission, and are not covered by the MIT licence. The games in the screenshots belong to their owners.
