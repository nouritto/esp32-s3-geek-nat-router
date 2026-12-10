#ifndef _DEV_CONFIG_H_
#define _DEV_CONFIG_H_

#include <stdint.h>
#include <stdio.h>
#include "Debug.h"
#include "pgmspace.h"

#define UBYTE   uint8_t
#define UWORD   uint16_t
#define UDOUBLE uint32_t

/**
 * ESP32-S3-GEEK ST7789 LCD GPIO config
 */
#define DEV_RST_PIN  9
#define DEV_DC_PIN   8
#define DEV_CS_PIN   10
#define DEV_BL_PIN   7
#define DEV_MOSI_PIN 11
#define DEV_SCLK_PIN 12

#ifdef __cplusplus
extern "C" {
    #endif

    void DEV_Digital_Write(UWORD Pin, UBYTE Value);
    UBYTE DEV_Digital_Read(UWORD Pin);
    void DEV_SPI_WRITE(UBYTE dat);
    void DEV_SPI_WRITE_BUF(const UBYTE *buf, UDOUBLE len);
    void DEV_Delay_ms(UDOUBLE xms);
    void DEV_Set_BL(UWORD Pin, UWORD Value);
    void Config_Init(void);

    #ifdef __cplusplus
}
#endif

#endif
