#include <string.h>
#include "nvs.h"
#include "sdkconfig.h"
#include "settings.h"

void settings_load(boat_settings_t *s)
{
    memset(s, 0, sizeof *s);
    strlcpy(s->name, CONFIG_BOAT_NAME, sizeof s->name);
    strlcpy(s->ssid, CONFIG_BOAT_WIFI_SSID, sizeof s->ssid);
    strlcpy(s->pass, CONFIG_BOAT_WIFI_PASSWORD, sizeof s->pass);
    strlcpy(s->host, CONFIG_BOAT_SIGNALK_HOST, sizeof s->host);
    s->port = CONFIG_BOAT_SIGNALK_PORT;

    nvs_handle_t h;
    if (nvs_open("boatcfg", NVS_READONLY, &h) != ESP_OK) return;
    size_t n;
    n = sizeof s->name; nvs_get_str(h, "name", s->name, &n);
    n = sizeof s->ssid; nvs_get_str(h, "ssid", s->ssid, &n);
    n = sizeof s->pass; nvs_get_str(h, "pass", s->pass, &n);
    n = sizeof s->host; nvs_get_str(h, "host", s->host, &n);
    nvs_get_u16(h, "port", &s->port);
    nvs_close(h);
}

void settings_save(const boat_settings_t *s)
{
    nvs_handle_t h;
    if (nvs_open("boatcfg", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "name", s->name);
    nvs_set_str(h, "ssid", s->ssid);
    nvs_set_str(h, "pass", s->pass);
    nvs_set_str(h, "host", s->host);
    nvs_set_u16(h, "port", s->port);
    nvs_commit(h);
    nvs_close(h);
}
