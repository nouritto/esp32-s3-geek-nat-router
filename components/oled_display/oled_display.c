/* Display driver:
 * - ESP32-S3: Waveshare ESP32-S3-GEEK 1.14" ST7789 SPI LCD (240x135)
 * - ESP32-C3: SSD1306 72x40 I2C OLED
 */

#include "oled_display.h"

#if defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32S3)

#include <string.h>
#include <stdio.h>
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_netif_ip_addr.h"
#include "esp_wifi.h"
#include "lwip/ip4_addr.h"

#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include "lcd_bridge.h"
#else
#include "font5x7.h"
#include "driver/i2c_master.h"
#endif

/* Extern router globals */
extern bool ap_connect;
extern uint16_t connect_count;
extern uint32_t my_ip;
extern uint32_t my_ap_ip;
extern char *ssid;
extern char *ap_ssid;
extern uint64_t sta_bytes_sent;
extern uint64_t sta_bytes_received;
extern void resync_connect_count(void);
extern bool vpn_is_connected(void);

static const char *TAG = "oled";
#define PARAM_NAMESPACE "esp32_nat"

static void format_ip(char *out, size_t out_sz, uint32_t ip)
{
    if (ip == 0) {
        snprintf(out, out_sz, "No IP");
        return;
    }
    ip4_addr_t addr;
    addr.addr = ip;
    snprintf(out, out_sz, IPSTR, IP2STR(&addr));
}

#if defined(CONFIG_IDF_TARGET_ESP32S3)

/* ---- ESP32-S3-GEEK ST7789 LCD Task ---- */

static void lcd_task(void *arg)
{
    (void)arg;
    lcd_bridge_init();
    ESP_LOGI(TAG, "ST7789 240x135 LCD running on SPI (MOSI=11 SCLK=12 CS=10 DC=8 RST=9 BL=7)");

    int resync_counter = 0;
    char ap_ip_buf[20];
    char sta_ip_buf[20];

    while (true) {
        if (++resync_counter >= 120) {
            resync_connect_count();
            resync_counter = 0;
        }

        format_ip(ap_ip_buf, sizeof(ap_ip_buf), my_ap_ip);
        format_ip(sta_ip_buf, sizeof(sta_ip_buf), my_ip);

        int rssi = 0;
        bool has_rssi = false;
        if (ap_connect) {
            wifi_ap_record_t ap_info;
            if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
                rssi = ap_info.rssi;
                has_rssi = true;
            }
        }

        lcd_bridge_render_stats(ap_ssid,
                                ap_ip_buf,
                                ap_connect,
                                vpn_is_connected(),
                                sta_ip_buf,
                                rssi,
                                has_rssi,
                                connect_count,
                                sta_bytes_received,
                                sta_bytes_sent);

        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

#else

/* ---- ESP32-C3 I2C SSD1306 Implementation ---- */

#define OLED_WIDTH        72
#define OLED_HEIGHT       40
#define OLED_PAGES        5
#define OLED_COL_OFFSET   28
#define FB_SIZE           (OLED_WIDTH * OLED_PAGES)
#define OLED_PAGE_INTERVAL 2000
#define CHAR_W            6
#define MAX_COLS          (OLED_WIDTH / CHAR_W)

static uint8_t framebuffer[FB_SIZE];
static i2c_master_bus_handle_t i2c_bus = NULL;
static i2c_master_dev_handle_t i2c_dev = NULL;

static void fb_clear(void) { memset(framebuffer, 0, FB_SIZE); }

static void fb_draw_char(int col, int page, char c)
{
    if (col < 0 || col >= OLED_WIDTH - 4 || page < 0 || page >= OLED_PAGES) return;
    if (c < 0x20 || c > 0x7E) c = '?';
    const uint8_t *glyph = &font5x7[(c - 0x20) * 5];
    for (int i = 0; i < 5; i++) {
        framebuffer[page * OLED_WIDTH + col + i] = glyph[i];
    }
}

static void fb_draw_string(int page, const char *str)
{
    int col = 0;
    for (int i = 0; str[i] && i < MAX_COLS; i++) {
        fb_draw_char(col, page, str[i]);
        col += CHAR_W;
    }
}

static esp_err_t oled_cmd(uint8_t cmd)
{
    uint8_t buf[2] = { 0x00, cmd };
    return i2c_master_transmit(i2c_dev, buf, sizeof(buf), 100);
}

static esp_err_t oled_init_display(void)
{
    static const uint8_t init_cmds[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x27, 0xD3, 0x00, 0x40,
        0x8D, 0x14, 0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12,
        0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF,
    };
    for (size_t i = 0; i < sizeof(init_cmds); i++) {
        esp_err_t err = oled_cmd(init_cmds[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

static esp_err_t oled_flush(void)
{
    esp_err_t err;
    err = oled_cmd(0x21); if (err != ESP_OK) return err;
    err = oled_cmd(OLED_COL_OFFSET); if (err != ESP_OK) return err;
    err = oled_cmd(OLED_COL_OFFSET + OLED_WIDTH - 1); if (err != ESP_OK) return err;
    err = oled_cmd(0x22); if (err != ESP_OK) return err;
    err = oled_cmd(0); if (err != ESP_OK) return err;
    err = oled_cmd(OLED_PAGES - 1); if (err != ESP_OK) return err;

    static uint8_t tx_buf[1 + FB_SIZE];
    tx_buf[0] = 0x40;
    memcpy(&tx_buf[1], framebuffer, FB_SIZE);
    return i2c_master_transmit(i2c_dev, tx_buf, sizeof(tx_buf), 200);
}

static void render_status_c3(void)
{
    char line[24];
    fb_clear();
    fb_draw_string(0, ap_ssid != NULL ? ap_ssid : "NO AP");

    if (ap_connect) {
        const char *status = vpn_is_connected() ? "VPN" : "UP";
        wifi_ap_record_t ap_info;
        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
            snprintf(line, sizeof(line), "%s %ddBm", status, ap_info.rssi);
        } else {
            snprintf(line, sizeof(line), "%s", status);
        }
        fb_draw_string(1, line);
    } else {
        fb_draw_string(1, "DOWN");
    }

    if (ap_connect && my_ip != 0) {
        format_ip(line, sizeof(line), my_ip);
        int len = strlen(line);
        fb_draw_string(2, len > MAX_COLS ? line + (len - MAX_COLS) : line);
    } else {
        fb_draw_string(2, "No IP");
    }

    snprintf(line, sizeof(line), "Clients: %d", connect_count);
    fb_draw_string(3, line);

    snprintf(line, sizeof(line), "%.1f/%.1f MB",
             sta_bytes_sent / (1024.0 * 1024.0),
             sta_bytes_received / (1024.0 * 1024.0));
    fb_draw_string(4, line);
}

static void oled_task(void *arg)
{
    int sda = ((int *)arg)[0];
    int scl = ((int *)arg)[1];

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = -1,
        .sda_io_num = sda,
        .scl_io_num = scl,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    if (i2c_new_master_bus(&bus_cfg, &i2c_bus) != ESP_OK) {
        vTaskDelete(NULL);
        return;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = OLED_I2C_ADDR,
        .scl_speed_hz = 400000,
    };
    if (i2c_master_bus_add_device(i2c_bus, &dev_cfg, &i2c_dev) != ESP_OK ||
        oled_init_display() != ESP_OK) {
        if (i2c_dev) { i2c_master_bus_rm_device(i2c_dev); i2c_dev = NULL; }
        i2c_del_master_bus(i2c_bus);
    i2c_bus = NULL;
    vTaskDelete(NULL);
    return;
        }

        int resync_counter = 0;
        while (true) {
            if (++resync_counter >= 30) {
                resync_connect_count();
                resync_counter = 0;
            }
            render_status_c3();
            if (oled_flush() != ESP_OK) break;
            vTaskDelay(pdMS_TO_TICKS(OLED_PAGE_INTERVAL));
        }

        if (i2c_dev) { i2c_master_bus_rm_device(i2c_dev); i2c_dev = NULL; }
        if (i2c_bus) { i2c_del_master_bus(i2c_bus); i2c_bus = NULL; }
        vTaskDelete(NULL);
}

#endif /* CONFIG_IDF_TARGET_ESP32S3 */

/* ---- Public API ---- */

static int gpio_pins[2];

void oled_display_init(void)
{
    bool enabled = false;
    int sda = OLED_DEFAULT_SDA;
    int scl = OLED_DEFAULT_SCL;

    oled_display_get_config(&enabled, &sda, &scl);

    if (!enabled) {
        ESP_LOGI(TAG, "Display disabled");
        return;
    }

    #if defined(CONFIG_IDF_TARGET_ESP32S3)
    xTaskCreate(lcd_task, "lcd", 4096, NULL, 2, NULL);
    #else
    gpio_pins[0] = sda;
    gpio_pins[1] = scl;
    xTaskCreate(oled_task, "oled", 3072, gpio_pins, 2, NULL);
    #endif
}

void oled_display_enable(void)
{
    nvs_handle_t nvs;
    if (nvs_open(PARAM_NAMESPACE, NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_i32(nvs, "oled_en", 1);
        nvs_commit(nvs);
        nvs_close(nvs);
    }
}

void oled_display_disable(void)
{
    nvs_handle_t nvs;
    if (nvs_open(PARAM_NAMESPACE, NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_i32(nvs, "oled_en", 0);
        nvs_commit(nvs);
        nvs_close(nvs);
    }
}

void oled_display_set_gpio(int sda, int scl)
{
    nvs_handle_t nvs;
    if (nvs_open(PARAM_NAMESPACE, NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_i32(nvs, "oled_sda", sda);
        nvs_set_i32(nvs, "oled_scl", scl);
        nvs_commit(nvs);
        nvs_close(nvs);
    }
}

void oled_display_get_config(bool *enabled, int *sda, int *scl)
{
    nvs_handle_t nvs;
    int32_t val;

    #if defined(CONFIG_IDF_TARGET_ESP32S3)
    *enabled = true;   /* Enabled by default on ESP32-S3-GEEK */
    #else
    *enabled = false;
    #endif
    *sda = OLED_DEFAULT_SDA;
    *scl = OLED_DEFAULT_SCL;

    if (nvs_open(PARAM_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK)
        return;

    if (nvs_get_i32(nvs, "oled_en", &val) == ESP_OK)
        *enabled = (val != 0);
    if (nvs_get_i32(nvs, "oled_sda", &val) == ESP_OK)
        *sda = (int)val;
    if (nvs_get_i32(nvs, "oled_scl", &val) == ESP_OK)
        *scl = (int)val;

    nvs_close(nvs);
}

#endif /* CONFIG_IDF_TARGET_ESP32C3 || CONFIG_IDF_TARGET_ESP32S3 */
