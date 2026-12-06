#include "boat_data.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

boat_data_t g_boat;
static SemaphoreHandle_t s_mtx;

void boat_data_init(void)
{
    s_mtx = xSemaphoreCreateMutex();
    g_boat = (boat_data_t){
        .lat = NAN, .lon = NAN,
        .sog = NAN, .stw = NAN, .cog = NAN, .hdg = NAN, .depth = NAN,
        .aws = NAN, .tws = NAN, .awa = NAN, .wtemp = NAN, .atemp = NAN, .pressure = NAN,
        .soc = NAN, .volt_h = NAN, .curr_h = NAN, .volt_s = NAN,
        .solar = NAN, .solar_day = NAN, .rpm = NAN, .eng_hours = NAN,
        .water = NAN, .fuel = NAN, .grey = NAN, .black = NAN,
        .link = LINK_SIM,
    };
}

void boat_data_lock(void)   { xSemaphoreTake(s_mtx, portMAX_DELAY); }
void boat_data_unlock(void) { xSemaphoreGive(s_mtx); }

void boat_data_get(boat_data_t *out)
{
    boat_data_lock();
    *out = g_boat;
    boat_data_unlock();
}
