// Waveshare ESP32-S3-Touch-LCD-7 (V1.2): pins
#pragma once

// I2C: CH422G expander, GT911 touch
#define PIN_I2C_SDA     8
#define PIN_I2C_SCL     9
#define PIN_TOUCH_INT   4

// LCD (ST7262), 16-bit parallel RGB565
#define LCD_W           800
#define LCD_H           480
#define PIN_LCD_VSYNC   3
#define PIN_LCD_HSYNC   46
#define PIN_LCD_DE      5
#define PIN_LCD_PCLK    7
#define PINS_LCD_DATA { \
    14, 38, 18, 17, 10,     /* B0-B4 */ \
    39, 0, 45, 48, 47, 21,  /* G0-G5 */ \
    1, 2, 42, 41, 40 }      /* R0-R4 */

// CH422G outputs (EXIO0-7), as bits
#define EXIO_TOUCH_RST  (1 << 1)    // low = reset
#define EXIO_BACKLIGHT  (1 << 2)    // high = on
#define EXIO_LCD_RST    (1 << 3)    // low = reset
#define EXIO_SD_CS      (1 << 4)    // low = selected
#define EXIO_USB_SEL    (1 << 5)    // MUST stay low: high gives GPIO 19/20 to CAN and kills the USB
#define EXIO_LCD_VDD_EN (1 << 6)    // high = LCD powered

// SD card (SPI); its chip select is EXIO_SD_CS
#define PIN_SD_MOSI     11
#define PIN_SD_SCK      12
#define PIN_SD_MISO     13

// PCM5102 DAC on the UART2 header and the Sensor AD connector. The UART slide switch must be on
// UART2; SCK of the DAC to GND
#define PIN_I2S_BCK     44          // UART2 RXD
#define PIN_I2S_LCK     43          // UART2 TXD
#define PIN_I2S_DIN     6           // Sensor AD
