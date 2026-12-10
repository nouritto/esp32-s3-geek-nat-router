#ifndef LCD_BRIDGE_H
#define LCD_BRIDGE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
    #endif

    void lcd_bridge_init(void);
    void lcd_bridge_render_stats(const char *ap_ssid,
                                 const char *ap_ip,
                                 bool sta_connected,
                                 bool vpn_connected,
                                 const char *sta_ip,
                                 int rssi,
                                 bool has_rssi,
                                 uint16_t client_count,
                                 uint64_t rx_bytes,
                                 uint64_t tx_bytes);

    #ifdef __cplusplus
}
#endif

#endif
