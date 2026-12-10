#include "lcd_bridge.h"
#include "DEV_Config.h"
#include "LCD_Driver.h"
#include "GUI_Paint.h"
#include "fonts.h"
#include "esp_heap_caps.h"
#include <stdio.h>
#include <string.h>

#define ROW_W 240
#define ROW_H 22
#define NUM_ROWS 6

static uint16_t *s_row_buf = NULL;
static char s_prev_text[NUM_ROWS][24];
static UWORD s_prev_color[NUM_ROWS];

static void format_bytes(uint64_t bytes, char *out, size_t len)
{
    if (bytes >= 1024ULL * 1024 * 1024) {
        snprintf(out, len, "%.1f GB", (double)bytes / (1024.0 * 1024.0 * 1024.0));
    } else if (bytes >= 1024ULL * 1024) {
        snprintf(out, len, "%.1f MB", (double)bytes / (1024.0 * 1024.0));
    } else {
        snprintf(out, len, "%llu KB", (unsigned long long)(bytes / 1024ULL));
    }
}

/* Render one 240x22 row into SRAM and push via single SPI DMA transfer */
static void draw_row_dma(int row_idx, const char *text, UWORD fg_color, bool force)
{
    if (row_idx < 0 || row_idx >= NUM_ROWS || !s_row_buf) return;

    if (!force &&
        s_prev_color[row_idx] == fg_color &&
        strncmp(s_prev_text[row_idx], text, sizeof(s_prev_text[row_idx])) == 0) {
        return; // Unchanged: skip SPI transfer completely
    }

    strncpy(s_prev_text[row_idx], text, sizeof(s_prev_text[row_idx]) - 1);
    s_prev_text[row_idx][sizeof(s_prev_text[row_idx]) - 1] = '\0';
    s_prev_color[row_idx] = fg_color;

    // Fill 240x22 DMA buffer with BLACK (0x0000)
    memset(s_row_buf, 0, ROW_W * ROW_H * sizeof(uint16_t));

    // Byte-swapped big-endian RGB565 color for ST7789
    uint16_t color_be = (fg_color >> 8) | (fg_color << 8);

    // Draw Font20 glyphs directly into the 240x22 row buffer (Y offset = 1px)
    int cursor_x = 2;
    const uint16_t bytes_per_glyph_row = (Font20.Width + 7) / 8;

    for (size_t c = 0; text[c] != '\0'; c++) {
        if (cursor_x + Font20.Width > ROW_W) break;
        char ch = text[c];
        if (ch < ' ' || ch > '~') ch = '?';

        const uint8_t *glyph = &Font20.table[(ch - ' ') * Font20.Height * bytes_per_glyph_row];

        for (uint16_t gy = 0; gy < Font20.Height && (gy + 1) < ROW_H; gy++) {
            uint16_t *dst_row = &s_row_buf[(gy + 1) * ROW_W + cursor_x];
            const uint8_t *src_row = &glyph[gy * bytes_per_glyph_row];
            for (uint16_t gx = 0; gx < Font20.Width; gx++) {
                if (src_row[gx / 8] & (0x80 >> (gx % 8))) {
                    dst_row[gx] = color_be;
                }
            }
        }
        cursor_x += Font20.Width;
    }

    UWORD y_start = (UWORD)(row_idx * ROW_H + 1);
    LCD_DrawBuffer(0, y_start, ROW_W - 1, y_start + ROW_H - 1,
                   (const UBYTE *)s_row_buf, ROW_W * ROW_H * sizeof(uint16_t));
}

extern "C" void lcd_bridge_init(void)
{
    Config_Init();
    LCD_Init();
    LCD_SetBacklight(180);

    // Clear full 240x135 screen once at boot
    Paint_NewImage(LCD_HEIGHT, LCD_WIDTH, ROTATE_0, BLACK);
    Paint_Clear(BLACK);

    s_row_buf = (uint16_t *)heap_caps_malloc(ROW_W * ROW_H * sizeof(uint16_t), MALLOC_CAP_DMA);
    memset(s_prev_text, 0, sizeof(s_prev_text));
    memset(s_prev_color, 0, sizeof(s_prev_color));

    draw_row_dma(2, "NAT Router...", CYAN, true);
    // Mark row 2 dirty again so first stats pass overwrites it cleanly
    s_prev_text[2][0] = '\0';
}

extern "C" void lcd_bridge_render_stats(const char *ap_ssid,
                                        const char *ap_ip,
                                        bool sta_connected,
                                        bool vpn_connected,
                                        const char *sta_ip,
                                        int rssi,
                                        bool has_rssi,
                                        uint16_t client_count,
                                        uint64_t rx_bytes,
                                        uint64_t tx_bytes)
{
    char line[24];
    char rx_str[16];
    char tx_str[16];

    format_bytes(rx_bytes, rx_str, sizeof(rx_str));
    format_bytes(tx_bytes, tx_str, sizeof(tx_str));

    // Row 0: AP SSID
    snprintf(line, sizeof(line), "AP:%.14s", (ap_ssid && ap_ssid[0]) ? ap_ssid : "NO AP");
    draw_row_dma(0, line, YELLOW, false);

    // Row 1: AP Gateway IP
    snprintf(line, sizeof(line), "%s", (ap_ip && ap_ip[0]) ? ap_ip : "0.0.0.0");
    draw_row_dma(1, line, WHITE, false);

    // Row 2: Uplink / WAN IP
    if (sta_connected) {
        snprintf(line, sizeof(line), "%s", (sta_ip && sta_ip[0]) ? sta_ip : "No IP");
        draw_row_dma(2, line, vpn_connected ? CYAN : GREEN, false);
    } else {
        draw_row_dma(2, "UPLINK DOWN", RED, false);
    }

    // Row 3: Connected clients, VPN/UP tag, and WiFi RSSI
    if (sta_connected && has_rssi) {
        snprintf(line, sizeof(line), "C:%u %s %ddB",
                 (unsigned)client_count, vpn_connected ? "VPN" : "UP", rssi);
    } else if (sta_connected) {
        snprintf(line, sizeof(line), "C:%u %s",
                 (unsigned)client_count, vpn_connected ? "VPN" : "UP");
    } else {
        snprintf(line, sizeof(line), "Clients: %u", (unsigned)client_count);
    }
    draw_row_dma(3, line, CYAN, false);

    // Row 4: RX traffic
    snprintf(line, sizeof(line), "RX: %s", rx_str);
    draw_row_dma(4, line, LIGHTGREEN, false);

    // Row 5: TX traffic
    snprintf(line, sizeof(line), "TX: %s", tx_str);
    draw_row_dma(5, line, WHITE, false);
}