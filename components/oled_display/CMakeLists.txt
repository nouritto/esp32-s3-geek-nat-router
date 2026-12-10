if(IDF_TARGET STREQUAL "esp32s3")
    set(OLED_SRCS
        "oled_display.c"
        "lcd/DEV_Config.cpp"
        "lcd/LCD_Driver.cpp"
        "lcd/GUI_Paint.cpp"
        "lcd/font16.cpp"
        "lcd/font20.cpp"
        "lcd/image.cpp"
        "lcd/lcd_bridge.cpp"
    )
    set(OLED_INC "include" "lcd")
    set(OLED_REQUIRES esp_driver_spi esp_driver_ledc esp_driver_gpio nvs_flash freertos log lwip esp_netif esp_wifi)
elseif(IDF_TARGET STREQUAL "esp32c3")
    set(OLED_SRCS "oled_display.c")
    set(OLED_INC "include")
    set(OLED_REQUIRES esp_driver_i2c nvs_flash freertos log lwip esp_netif esp_wifi esp_driver_gpio)
else()
    set(OLED_SRCS "")
    set(OLED_INC "include")
    set(OLED_REQUIRES "")
endif()

idf_component_register(
    SRCS ${OLED_SRCS}
    INCLUDE_DIRS ${OLED_INC}
    REQUIRES ${OLED_REQUIRES}
)

if(OLED_SRCS)
    target_compile_options(${COMPONENT_LIB} PRIVATE -Os)
endif()
