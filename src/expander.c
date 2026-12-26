#include "expander.h"
#include "board.h"
#include "esp_check.h"

// The CH422G has no register numbers: each register is an I2C address of its own
#define CH422G_SET      0x24        // mode; bit 0 = EXIO0-7 are outputs
#define CH422G_OUT      0x38        // EXIO0-7 levels
#define TIMEOUT_MS      50

static const char *TAG = "expander";
static i2c_master_dev_handle_t dev_set, dev_out;
static uint8_t out = EXIO_TOUCH_RST | EXIO_SD_CS | EXIO_LCD_VDD_EN;

static esp_err_t add(i2c_master_bus_handle_t bus, uint8_t address, i2c_master_dev_handle_t *dev)
{
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = address,
        .scl_speed_hz = 400000,
    };
    return i2c_master_bus_add_device(bus, &cfg, dev);
}

esp_err_t expander_write(uint8_t set, uint8_t clear)
{
    uint8_t v = ((out | set) & ~clear) & ~EXIO_USB_SEL;
    ESP_RETURN_ON_ERROR(i2c_master_transmit(dev_out, &v, 1, TIMEOUT_MS), TAG, "write");
    out = v;
    return ESP_OK;
}

esp_err_t expander_init(i2c_master_bus_handle_t bus)
{
    ESP_RETURN_ON_ERROR(add(bus, CH422G_SET, &dev_set), TAG, "add");
    ESP_RETURN_ON_ERROR(add(bus, CH422G_OUT, &dev_out), TAG, "add");
    // Levels first, outputs on second: the levels power up high, and USB_SEL must never be
    ESP_RETURN_ON_ERROR(expander_write(0, 0), TAG, "levels");
    const uint8_t outputs_on = 0x01;
    return i2c_master_transmit(dev_set, &outputs_on, 1, TIMEOUT_MS);
}
