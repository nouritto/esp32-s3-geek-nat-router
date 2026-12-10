# Display Port Notes: `esp32_nat_router` on Waveshare ESP32-S3-GEEK

## Project Overview
* **Base Repository:** `martin-ger/esp32_nat_router` (ESP-IDF C firmware)
* **Target Hardware:** Waveshare **ESP32-S3-GEEK** (ESP32-S3R2, onboard 1.14" 135×240 ST7789 SPI IPS LCD)
* **Build Pipeline:** GitHub Actions workflow (`.github/workflows/build-esp32s3.yml`) running inside the `espressif/idf:release-v5.5` Docker container (used instead of local builds to avoid ESP-IDF 6.1 compatibility issues).
* **Integration Strategy:** Kept `components/oled_display` and its public header (`include/oled_display.h`) intact so `main/esp32_nat_router.c` requires zero edits. Replaced the I2C SSD1306 backend on `CONFIG_IDF_TARGET_ESP32S3` with Waveshare's Arduino ST7789 C++ driver files ported to native ESP-IDF.

---

## Directory Structure (`components/oled_display/`)

```text
components/oled_display/
├── CMakeLists.txt              # Compiles C + C++ LCD sources on esp32s3; keeps C3 I2C path
├── font5x7.h                   # Original 5x7 font (used only on esp32c3)
├── include/
│   └── oled_display.h          # Original public API (untouched)
├── oled_display.c              # FreeRTOS task polling router globals & calling lcd_bridge
└── lcd/
    ├── Debug.h                 # Waveshare debug macros
    ├── DEV_Config.h            # ESP-IDF pin definitions & C-linkage hardware API
    ├── DEV_Config.cpp          # ESP-IDF SPI2 (Mode 3, 40 MHz), GPIO, and LEDC PWM backlight
    ├── font20.cpp              # 14x20 bitmap font table
    ├── fonts.h                 # Font struct definitions
    ├── GUI_Paint.cpp           # Waveshare drawing primitives (patched for ESP-IDF C++)
    ├── GUI_Paint.h             # Drawing API & RGB565 color defines
    ├── image.cpp / image.h     # Waveshare image arrays
    ├── LCD_Driver.cpp          # ST7789 init & cursor commands (calibrated for 240x135 landscape)
    ├── LCD_Driver.h            # LCD_WIDTH=135, LCD_HEIGHT=240
    ├── pgmspace.h              # Compatibility shim mapping PROGMEM / pgm_read_* to direct memory reads
    ├── lcd_bridge.h            # extern "C" interface exposed to oled_display.c
    └── lcd_bridge.cpp          # Renders 6 landscape rows of router stats using Font20
```

---

## Hardware Pinout & Critical Calibrations (Do Not Revert)

### 1. ESP32-S3-GEEK ST7789 SPI Pinout (`lcd/DEV_Config.h`)
* `DEV_MOSI_PIN`: `11`
* `DEV_SCLK_PIN`: `12`
* `DEV_CS_PIN`: `10` (toggled manually in `LCD_Driver.cpp`, so `spics_io_num = -1` in `spi_device_interface_config_t`)
* `DEV_DC_PIN`: `8`
* `DEV_RST_PIN`: `9`
* `DEV_BL_PIN`: `7` (driven via LEDC PWM `LEDC_CHANNEL_0` at 5 kHz)

### 2. Landscape Orientation & Pixel Offsets
* `LCD_Init()` in `LCD_Driver.cpp` sets hardware `MADCTL` (`0x36`) to `0x70` (horizontal/landscape).
* `Paint_NewImage` in `lcd_bridge.cpp` **must** use `ROTATE_0` (using `ROTATE_90` double-rotates back to portrait) and swapped dimensions `Paint_NewImage(LCD_HEIGHT, LCD_WIDTH, ROTATE_0, BLACK)` (`240 × 135`) so text is not clipped at `x = 135`.
* `LCD_SetCursor()` in `LCD_Driver.cpp` requires `Xstart + 40` / `Xend + 40` and `Ystart + 53` / `Yend + 53` (`+52` leaves a 1-pixel noise line at the bottom edge):
  ```cpp
  void LCD_SetCursor(UWORD Xstart, UWORD Ystart, UWORD Xend, UWORD Yend)
  { 
    LCD_WriteReg(0x2a);
    LCD_WriteData_Word(Xstart + 40);
    LCD_WriteData_Word(Xend   + 40);
    LCD_WriteReg(0x2b);
    LCD_WriteData_Word(Ystart + 53);
    LCD_WriteData_Word(Yend   + 53);

    LCD_WriteReg(0x2C);
  }
  ```

### 3. ESP-IDF C++ Compiler Fixes in `lcd/GUI_Paint.cpp`
* Removed trailing `\` from the multi-line `//` comment at line 99 (ESP-IDF promotes `-Werror=comment` to a build error).
* Replaced Arduino's `dtostrf(Nummber, 0, Decimal_Point + 2, Str)` at line 614 with `snprintf(Str, sizeof(Str), "%.*f", Decimal_Point + 2, Nummber)`.

### 4. CMake & Build Notes (`components/oled_display/CMakeLists.txt`)
* `REQUIRES` for `esp32s3` includes:
  ```cmake
  esp_driver_spi esp_driver_ledc esp_driver_gpio nvs_flash freertos log lwip esp_netif esp_wifi
  ```
* GitHub Actions workflow runs `. /opt/esp/idf/export.sh` before:
  ```bash
  idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.esp32s3" set-target esp32s3
  idf.py build
  ```

---

## Current Screen Layout (`lcd_bridge.cpp`)
* **Canvas:** 240×135 px landscape, 6 rows × 22 px height, `Font20` (14×20 px glyphs, up to 17 chars/line), enabled by default on `esp32s3` (`oled_display_get_config` sets `*enabled = true` unless disabled via NVS `oled_en = 0`).
* **Row 0 (Yellow):** `AP:<ap_ssid>` (up to 14 chars)
* **Row 1 (White):** AP Gateway IP (`my_ap_ip`, e.g., `192.168.4.1`)
* **Row 2 (Green / Cyan / Red):** STA/WAN IP (`my_ip`, cyan when VPN active, green when connected, red `UPLINK DOWN` when disconnected)
* **Row 3 (Cyan):** Connected client count, `UP`/`VPN` state, and uplink RSSI (`C:<count> UP -55dB`)
* **Row 4 (Light Green):** Total downloaded bytes (`RX: <KB/MB/GB>`)
* **Row 5 (White):** Total uploaded bytes (`TX: <KB/MB/GB>`)