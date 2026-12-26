#include "storage.h"
#include "board.h"
#include "expander.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

#define HOST SPI2_HOST

static const char *TAG = "storage";
static sdmmc_card_t *card;

// A card that has just got its power wants at least 74 clocks while it is not selected
static esp_err_t wake(void)
{
    const spi_device_interface_config_t cfg = { .clock_speed_hz = 400000, .spics_io_num = -1, .queue_size = 1 };
    spi_device_handle_t dev;
    esp_err_t err = expander_write(EXIO_SD_CS, 0);
    if (err == ESP_OK) err = spi_bus_add_device(HOST, &cfg, &dev);
    if (err != ESP_OK) return err;
    for (int i = 0; i < 5; i++) {
        spi_transaction_t t = { .flags = SPI_TRANS_USE_TXDATA, .length = 32, .tx_data = { 0xff, 0xff, 0xff, 0xff } };
        spi_device_polling_transmit(dev, &t);
    }
    spi_bus_remove_device(dev);
    return expander_write(0, EXIO_SD_CS);       // and from now on it is: nothing else is on this bus
}

static esp_err_t mount(void)
{
    static bool bus;
    if (!bus) {
        const spi_bus_config_t cfg = {
            .mosi_io_num = PIN_SD_MOSI, .miso_io_num = PIN_SD_MISO, .sclk_io_num = PIN_SD_SCK,
            .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = 4096,
        };
        esp_err_t err = spi_bus_initialize(HOST, &cfg, SPI_DMA_CH_AUTO);
        if (err != ESP_OK) return err;
        gpio_pullup_en(PIN_SD_MISO);
        bus = true;
    }
    esp_err_t err = wake();
    if (err != ESP_OK) return err;
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = HOST;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = HOST;
    slot.gpio_cs = SDSPI_SLOT_NO_CS;
    const esp_vfs_fat_mount_config_t fat = { .format_if_mount_failed = false, .max_files = 3 };
    return esp_vfs_fat_sdspi_mount(STORAGE_ROOT, &host, &slot, &fat, &card);
}

const char *storage_ready(bool *fresh)
{
    *fresh = false;
    if (card) {
        if (sdmmc_get_status(card) == ESP_OK) return NULL;
        esp_vfs_fat_sdcard_unmount(STORAGE_ROOT, card);     // taken out, or changed
        card = NULL;
    }
    esp_err_t err = mount();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "%s, %llu MB, %d kHz", card->cid.name,
                 (unsigned long long)card->csd.capacity * card->csd.sector_size >> 20, card->real_freq_khz);
        *fresh = true;
        return NULL;
    }
    card = NULL;
    ESP_LOGW(TAG, "no card: %s", esp_err_to_name(err));
    return err == ESP_FAIL ? "The SD card is not FAT32" : "No SD card";    // ESP_FAIL: no file system on it
}
