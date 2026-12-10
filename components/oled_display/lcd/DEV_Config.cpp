#include "DEV_Config.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "driver/ledc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static spi_device_handle_t s_spi_handle = NULL;

extern "C" void DEV_Digital_Write(UWORD Pin, UBYTE Value)
{
  gpio_set_level((gpio_num_t)Pin, Value ? 1 : 0);
}

extern "C" UBYTE DEV_Digital_Read(UWORD Pin)
{
  return (UBYTE)gpio_get_level((gpio_num_t)Pin);
}

extern "C" void DEV_Delay_ms(UDOUBLE xms)
{
  vTaskDelay(pdMS_TO_TICKS(xms));
}

extern "C" void DEV_SPI_WRITE(UBYTE dat)
{
  if (!s_spi_handle) return;
  spi_transaction_t t;
  memset(&t, 0, sizeof(t));
  t.length = 8;
  t.tx_data[0] = dat;
  t.flags = SPI_TRANS_USE_TXDATA;
  spi_device_polling_transmit(s_spi_handle, &t);
}

extern "C" void DEV_SPI_WRITE_BUF(const UBYTE *buf, UDOUBLE len)
{
    if (!s_spi_handle || len == 0) return;
    spi_transaction_t t;
    memset(&t, 0, sizeof(t));
    t.length = len * 8;
    t.tx_buffer = buf;
    spi_device_transmit(s_spi_handle, &t);
}

extern "C" void DEV_Set_BL(UWORD Pin, UWORD Value)
{
  (void)Pin;
  if (Value > 255) Value = 255;
  ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, Value);
  ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

extern "C" void Config_Init(void)
{
  // Configure control GPIOs
  gpio_config_t io_conf = {};
  io_conf.pin_bit_mask = (1ULL << DEV_CS_PIN) |
  (1ULL << DEV_RST_PIN) |
  (1ULL << DEV_DC_PIN);
  io_conf.mode = GPIO_MODE_OUTPUT;
  gpio_config(&io_conf);

  DEV_Digital_Write(DEV_CS_PIN, 1);
  DEV_Digital_Write(DEV_DC_PIN, 0);

  // Configure PWM backlight on DEV_BL_PIN (GPIO 7)
  ledc_timer_config_t ledc_timer = {};
  ledc_timer.speed_mode = LEDC_LOW_SPEED_MODE;
  ledc_timer.timer_num = LEDC_TIMER_0;
  ledc_timer.duty_resolution = LEDC_TIMER_8_BIT;
  ledc_timer.freq_hz = 5000;
  ledc_timer.clk_cfg = LEDC_AUTO_CLK;
  ledc_timer_config(&ledc_timer);

  ledc_channel_config_t ledc_channel = {};
  ledc_channel.speed_mode = LEDC_LOW_SPEED_MODE;
  ledc_channel.channel = LEDC_CHANNEL_0;
  ledc_channel.timer_sel = LEDC_TIMER_0;
  ledc_channel.intr_type = LEDC_INTR_DISABLE;
  ledc_channel.gpio_num = DEV_BL_PIN;
  ledc_channel.duty = 140;
  ledc_channel.hpoint = 0;
  ledc_channel_config(&ledc_channel);

  // Initialize SPI2 (MOSI=11, SCLK=12, SPI_MODE3 matching Waveshare demo)
  spi_bus_config_t buscfg = {};
  buscfg.mosi_io_num = DEV_MOSI_PIN;
  buscfg.miso_io_num = -1;
  buscfg.sclk_io_num = DEV_SCLK_PIN;
  buscfg.quadwp_io_num = -1;
  buscfg.quadhd_io_num = -1;
  buscfg.max_transfer_sz = 12000;

  spi_device_interface_config_t devcfg = {};
  devcfg.clock_speed_hz = 40 * 1000 * 1000;
  devcfg.mode = 3;
  devcfg.spics_io_num = -1; // CS is toggled manually by LCD_Driver.cpp
  devcfg.queue_size = 7;

  esp_err_t ret = spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO);
  if (ret == ESP_OK || ret == ESP_ERR_INVALID_STATE) {
    spi_bus_add_device(SPI2_HOST, &devcfg, &s_spi_handle);
  }
}
