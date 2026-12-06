#pragma once
/* Inställningar som användaren matar in på skärmen. Sparas i NVS.
 * Saknas sparade värden används standardvärdena från menuconfig. */
#include <stdint.h>

typedef struct {
    char name[32];
    char ssid[33];
    char pass[65];
    char host[64];
    uint16_t port;
} boat_settings_t;

void settings_load(boat_settings_t *s);
void settings_save(const boat_settings_t *s);
