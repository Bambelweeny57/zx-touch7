#include "touch.h"
#include "board.h"
#include "expander.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define GT911_ADDRESS   0x5d        // chosen by holding INT low during reset
#define REG_MAX_X       0x8048      // x and y resolution, 2 bytes each
#define REG_ID          0x8140      // "911"
#define REG_STATUS      0x814e      // bit 7: new reading, bits 0-3: fingers. Must be cleared after
#define TIMEOUT_MS      20

static const char *TAG = "touch";
static i2c_master_dev_handle_t dev;

static esp_err_t read_regs(uint16_t reg, uint8_t *data, size_t n)
{
    const uint8_t r[2] = { reg >> 8, reg };
    return i2c_master_transmit_receive(dev, r, 2, data, n, TIMEOUT_MS);
}

esp_err_t touch_init(i2c_master_bus_handle_t bus)
{
    gpio_config_t io = { .pin_bit_mask = 1ull << PIN_TOUCH_INT, .mode = GPIO_MODE_OUTPUT };
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "INT");
    gpio_set_level(PIN_TOUCH_INT, 0);
    ESP_RETURN_ON_ERROR(expander_write(0, EXIO_TOUCH_RST), TAG, "reset");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(expander_write(EXIO_TOUCH_RST, 0), TAG, "reset");
    vTaskDelay(pdMS_TO_TICKS(60));
    io.mode = GPIO_MODE_INPUT;
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "INT");
    vTaskDelay(pdMS_TO_TICKS(50));

    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = GT911_ADDRESS,
        .scl_speed_hz = 400000,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &cfg, &dev), TAG, "add");
    uint8_t id[4], res[4];
    ESP_RETURN_ON_ERROR(read_regs(REG_ID, id, 4), TAG, "no answer");
    ESP_RETURN_ON_ERROR(read_regs(REG_MAX_X, res, 4), TAG, "resolution");
    ESP_LOGI(TAG, "GT%.4s, %d x %d", (const char *)id, res[0] | res[1] << 8, res[2] | res[3] << 8);
    return ESP_OK;
}

int touch_read(touch_point_t *points)
{
    uint8_t d[1 + 8 * TOUCH_MAX];       // status, then for each: id, x, y, size (2 bytes each), 0
    if (read_regs(REG_STATUS, d, 1) != ESP_OK || !(d[0] & 0x80)) return -1;
    int n = d[0] & 15;
    if (n > TOUCH_MAX) n = TOUCH_MAX;
    if (n && read_regs(REG_STATUS, d, 1 + 8 * n) != ESP_OK) return -1;
    const uint8_t clear[3] = { REG_STATUS >> 8, REG_STATUS & 0xff, 0 };
    i2c_master_transmit(dev, clear, 3, TIMEOUT_MS);
    for (int i = 0; i < n; i++) {
        const uint8_t *p = d + 1 + 8 * i;
        points[i] = (touch_point_t){ .id = p[0], .x = p[1] | p[2] << 8, .y = p[3] | p[4] << 8 };
    }
    return n;
}
