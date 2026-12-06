/*
 * WiFi (via ESP32-C6, esp_hosted) + Signal K WebSocket-klient.
 * Om SSID eller Signal K-värd är tom i menuconfig körs simulerad data i stället.
 */
#include <string.h>
#include <stdlib.h>
#include <stddef.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_websocket_client.h"
#include "cJSON.h"
#include "sdkconfig.h"
#include "boat_data.h"
#include "settings.h"
#include "signalk.h"

static const char *TAG = "signalk";
static boat_settings_t s_cfg;

#define MS2KN   1.943844
#define RAD2DEG 57.2957795

/* ===================== Simulering ===================== */
static float wob(float v, float amp, float lo, float hi)
{
    float r = (esp_random() / (float)UINT32_MAX) - 0.5f;
    return fminf(hi, fmaxf(lo, v + r * amp));
}

static void sim_task(void *arg)
{
    boat_data_lock();
    boat_data_t *d = &g_boat;
    d->lat = 57.6890; d->lon = 11.8540; d->sog = 5.8f; d->stw = 5.6f; d->cog = 212; d->hdg = 208;
    d->depth = 12.4f; d->aws = 14; d->awa = -42; d->tws = 11; d->wtemp = 17.2f; d->atemp = 19.5f;
    d->pressure = 1013; d->soc = .78f; d->volt_h = 12.94f; d->curr_h = -6.2f; d->volt_s = 12.71f;
    d->solar = 180; d->solar_day = 640; d->rpm = 0; d->eng_hours = 1243.6f;
    d->water = .64f; d->fuel = .81f; d->grey = .22f; d->black = .35f;
    d->link = LINK_SIM;
    boat_data_unlock();

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        boat_data_lock();
        d->sog = wob(d->sog, .4f, 3.5f, 7.5f);  d->stw = d->sog - .2f;
        d->cog = wob(d->cog, 4, 200, 225);      d->hdg = d->cog - 4;
        d->depth = wob(d->depth, 1.4f, 1.8f, 25);
        d->aws = wob(d->aws, 1.5f, 6, 22);      d->awa = wob(d->awa, 5, -60, -25); d->tws = d->aws * .78f;
        d->curr_h = wob(d->curr_h, .8f, -12, -2);
        d->soc = fmaxf(.1f, d->soc - .00005f);  d->volt_h = 12.2f + d->soc * .95f;
        d->solar = wob(d->solar, 30, 0, 320);   d->solar_day += d->solar / 3600.f;
        d->pressure = wob(d->pressure, .2f, 1005, 1020);
        double nm = d->sog / 3600.0 / 60.0;     /* grader latitud per sekund */
        d->lat += nm * cos(d->cog / RAD2DEG);
        d->lon += nm * sin(d->cog / RAD2DEG) / cos(d->lat / RAD2DEG);
        boat_data_unlock();
    }
}

/* ===================== Signal K → boat_data ===================== */
typedef enum { CV_NONE, CV_KN, CV_DEG, CV_DEG360, CV_C, CV_HPA, CV_RPM, CV_HOURS, CV_WH } conv_t;
typedef struct { const char *path; size_t off; conv_t conv; } map_t;
#define F(field) offsetof(boat_data_t, field)

static const map_t MAP[] = {
    {"navigation.speedOverGround",         F(sog),       CV_KN},
    {"navigation.speedThroughWater",       F(stw),       CV_KN},
    {"navigation.courseOverGroundTrue",    F(cog),       CV_DEG360},
    {"navigation.headingMagnetic",         F(hdg),       CV_DEG360},
    {"environment.depth.belowTransducer",  F(depth),     CV_NONE},
    {"environment.depth.belowSurface",     F(depth),     CV_NONE},
    {"environment.wind.speedApparent",     F(aws),       CV_KN},
    {"environment.wind.angleApparent",     F(awa),       CV_DEG},
    {"environment.wind.speedTrue",         F(tws),       CV_KN},
    {"environment.water.temperature",      F(wtemp),     CV_C},
    {"environment.outside.temperature",    F(atemp),     CV_C},
    {"environment.outside.pressure",       F(pressure),  CV_HPA},
    {"propulsion.main.revolutions",        F(rpm),       CV_RPM},
    {"propulsion.main.runTime",            F(eng_hours), CV_HOURS},
    {"tanks.freshWater.0.currentLevel",    F(water),     CV_NONE},
    {"tanks.fuel.0.currentLevel",          F(fuel),      CV_NONE},
    {"tanks.wasteWater.0.currentLevel",    F(grey),      CV_NONE},
    {"tanks.blackWater.0.currentLevel",    F(black),     CV_NONE},
};

static float conv(conv_t c, double v)
{
    switch (c) {
    case CV_KN:     return v * MS2KN;
    case CV_DEG:    return v * RAD2DEG;
    case CV_DEG360: { double d = fmod(v * RAD2DEG, 360.0); return d < 0 ? d + 360 : d; }
    case CV_C:      return v - 273.15;
    case CV_HPA:    return v / 100.0;
    case CV_RPM:    return v * 60.0;
    case CV_HOURS:  return v / 3600.0;
    case CV_WH:     return v / 3600.0;   /* J → Wh */
    default:        return v;
    }
}

static char s_house[64], s_start[64];   /* "electrical.batteries.<id>." */

static bool ends_with(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && strcmp(s + a - b, suf) == 0;
}

/* Anropas med boat_data_lock() taget */
static void handle_value(const char *path, const cJSON *val)
{
    boat_data_t *d = &g_boat;
    if (strcmp(path, "navigation.position") == 0) {
        const cJSON *la = cJSON_GetObjectItem(val, "latitude"), *lo = cJSON_GetObjectItem(val, "longitude");
        if (cJSON_IsNumber(la) && cJSON_IsNumber(lo)) { d->lat = la->valuedouble; d->lon = lo->valuedouble; }
        return;
    }
    if (!cJSON_IsNumber(val)) return;
    double v = val->valuedouble;

    for (size_t i = 0; i < sizeof MAP / sizeof MAP[0]; i++) {
        if (strcmp(path, MAP[i].path) == 0) {
            *(float *)((char *)d + MAP[i].off) = conv(MAP[i].conv, v);
            return;
        }
    }
    size_t hl = strlen(s_house), sl = strlen(s_start);
    if (strncmp(path, s_house, hl) == 0) {
        const char *k = path + hl;
        if (!strcmp(k, "voltage"))                     d->volt_h = v;
        else if (!strcmp(k, "current"))                d->curr_h = v;
        else if (!strcmp(k, "capacity.stateOfCharge")) d->soc = v;
    } else if (strncmp(path, s_start, sl) == 0) {
        if (!strcmp(path + sl, "voltage")) d->volt_s = v;
    } else if (strncmp(path, "electrical.solar.", 17) == 0) {
        if (ends_with(path, ".panelPower"))      d->solar = v;
        else if (ends_with(path, ".yieldToday")) d->solar_day = conv(CV_WH, v);
    }
}

static void parse_delta(const char *json)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) return;
    const cJSON *updates = cJSON_GetObjectItem(root, "updates"), *u;
    boat_data_lock();
    cJSON_ArrayForEach(u, updates) {
        const cJSON *vals = cJSON_GetObjectItem(u, "values"), *v;
        cJSON_ArrayForEach(v, vals) {
            const cJSON *p = cJSON_GetObjectItem(v, "path");
            const cJSON *val = cJSON_GetObjectItem(v, "value");
            if (cJSON_IsString(p) && val) handle_value(p->valuestring, val);
        }
    }
    boat_data_unlock();
    cJSON_Delete(root);
}

/* ===================== WebSocket ===================== */
#define RX_MAX 16384
static char *s_rx;
static size_t s_rx_len;
static volatile bool s_need_subscribe;
static esp_websocket_client_handle_t s_ws;

static void set_link(boat_link_t l)
{
    boat_data_lock(); g_boat.link = l; boat_data_unlock();
}

static void ws_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_websocket_event_data_t *e = data;
    switch (id) {
    case WEBSOCKET_EVENT_CONNECTED:
        ESP_LOGI(TAG, "Ansluten till Signal K");
        s_need_subscribe = true;
        set_link(LINK_OK);
        break;
    case WEBSOCKET_EVENT_DISCONNECTED:
    case WEBSOCKET_EVENT_CLOSED:
        set_link(LINK_CONNECTING);
        break;
    case WEBSOCKET_EVENT_DATA:
        if (e->op_code != 0x1 && e->op_code != 0x0) break;      /* bara text/fortsättning */
        if (e->payload_offset == 0) s_rx_len = 0;
        if (s_rx_len + e->data_len < RX_MAX) {
            memcpy(s_rx + s_rx_len, e->data_ptr, e->data_len);
            s_rx_len += e->data_len;
        } else {
            s_rx_len = RX_MAX;                                   /* för stort: släng */
        }
        if (e->payload_offset + e->data_len >= e->payload_len) {
            if (s_rx_len < RX_MAX) { s_rx[s_rx_len] = 0; parse_delta(s_rx); }
            s_rx_len = 0;
        }
        break;
    default:
        break;
    }
}

/* Prenumerera bara på det panelen visar */
static const char *SUBSCRIBE =
    "{\"context\":\"vessels.self\",\"subscribe\":["
    "{\"path\":\"navigation.*\",\"period\":1000},"
    "{\"path\":\"environment.*\",\"period\":1000},"
    "{\"path\":\"electrical.*\",\"period\":2000},"
    "{\"path\":\"propulsion.*\",\"period\":2000},"
    "{\"path\":\"tanks.*\",\"period\":5000}]}";

/* ===================== WiFi ===================== */
static EventGroupHandle_t s_ev;
#define BIT_IP BIT0

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_ev, BIT_IP);
        set_link(LINK_NO_WIFI);
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        static bool sntp_started;
        ESP_LOGI(TAG, "WiFi ansluten");
        set_link(LINK_CONNECTING);
        if (!sntp_started) {
            esp_sntp_config_t sc = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
            esp_netif_sntp_init(&sc);
            sntp_started = true;
        }
        xEventGroupSetBits(s_ev, BIT_IP);
    }
}

static void wifi_init(void)
{
    s_ev = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wc));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL));

    wifi_config_t cfg = {0};
    strlcpy((char *)cfg.sta.ssid, s_cfg.ssid, sizeof cfg.sta.ssid);
    strlcpy((char *)cfg.sta.password, s_cfg.pass, sizeof cfg.sta.password);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
}

static void sk_task(void *arg)
{
    xEventGroupWaitBits(s_ev, BIT_IP, pdFALSE, pdTRUE, portMAX_DELAY);

    char uri[160];
    snprintf(uri, sizeof uri, "ws://%s:%d/signalk/v1/stream?subscribe=none",
             s_cfg.host, s_cfg.port);
    ESP_LOGI(TAG, "Ansluter till %s", uri);

    esp_websocket_client_config_t cfg = {
        .uri = uri,
        .buffer_size = 4096,
        .reconnect_timeout_ms = 3000,
        .network_timeout_ms = 10000,
    };
    s_ws = esp_websocket_client_init(&cfg);
    esp_websocket_register_events(s_ws, WEBSOCKET_EVENT_ANY, ws_event, NULL);
    esp_websocket_client_start(s_ws);

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        if (s_need_subscribe && esp_websocket_client_is_connected(s_ws)) {
            if (esp_websocket_client_send_text(s_ws, SUBSCRIBE, strlen(SUBSCRIBE), pdMS_TO_TICKS(2000)) > 0)
                s_need_subscribe = false;
        }
    }
}

void signalk_start(void)
{
    settings_load(&s_cfg);
    if (s_cfg.ssid[0] == 0 || s_cfg.host[0] == 0) {
        ESP_LOGW(TAG, "WiFi/Signal K ej inställt - kör simulering (ställ in via Inställningar på skärmen)");
        xTaskCreate(sim_task, "sim", 4096, NULL, 4, NULL);
        return;
    }
    snprintf(s_house, sizeof s_house, "electrical.batteries.%s.", CONFIG_BOAT_HOUSE_BATTERY);
    snprintf(s_start, sizeof s_start, "electrical.batteries.%s.", CONFIG_BOAT_START_BATTERY);
    s_rx = malloc(RX_MAX + 1);
    set_link(LINK_NO_WIFI);
    wifi_init();
    xTaskCreate(sk_task, "signalk", 6144, NULL, 5, NULL);
}
