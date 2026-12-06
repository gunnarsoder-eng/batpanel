/*
 * Båtpanel för VIEWE UEP4S070H1024V600C-WBA (ESP32-P4 + ESP32-C6, 7" 1024x600 MIPI-DSI, GT911 touch)
 * Skärm, touch och LVGL startas av VIEWE:s BSP (components/esp32_p4_s070_wba).
 */
#include <stdlib.h>
#include <time.h>
#include "nvs_flash.h"
#include "esp_log.h"
#include "lvgl.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "boat_data.h"
#include "signalk.h"
#include "ui.h"

static const char *TAG = "boat";

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);   /* svensk tid inkl. sommartid */
    tzset();

    boat_data_init();

    bsp_display_cfg_t cfg = {
        .lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG(),
        .buffer_size = BSP_LCD_DRAW_BUFF_SIZE,
        .double_buffer = BSP_LCD_DRAW_BUFF_DOUBLE,
        .flags = {
            .buff_dma = true,
            .buff_spiram = false,
            .sw_rotate = false,
        },
    };
    lv_display_t *disp = bsp_display_start_with_config(&cfg);
    if (!disp) {
        ESP_LOGE(TAG, "Skärmen kunde inte startas");
        return;
    }
    bsp_display_backlight_on();

    bsp_display_lock(0);
    ui_init();
    bsp_display_unlock();

    signalk_start();
}
