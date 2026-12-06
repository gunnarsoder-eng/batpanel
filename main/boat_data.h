#pragma once
/* Gemensam båtdata. Okända värden är NAN. Skrivs av signalk.c, läses av ui.c. */
#include <stdbool.h>
#include <math.h>

typedef enum {
    LINK_SIM = 0,       /* simulerad data */
    LINK_NO_WIFI,       /* väntar på WiFi */
    LINK_CONNECTING,    /* WiFi ok, ansluter till Signal K */
    LINK_OK,            /* tar emot data från Signal K */
} boat_link_t;

typedef struct {
    /* Navigering */
    double lat, lon;            /* grader */
    float sog, stw;             /* knop */
    float cog, hdg;             /* grader 0..360 */
    float depth;                /* meter */
    float aws, tws;             /* knop */
    float awa;                  /* grader, -180..180 (negativt = babord) */
    float wtemp, atemp;         /* °C */
    float pressure;             /* hPa */
    /* Energi */
    float soc;                  /* 0..1 */
    float volt_h, curr_h;       /* förbrukarbatteri: V, A (negativt = urladdning) */
    float volt_s;               /* startbatteri: V */
    float solar, solar_day;     /* W, Wh */
    float rpm, eng_hours;
    /* Tankar 0..1 */
    float water, fuel, grey, black;

    boat_link_t link;
} boat_data_t;

extern boat_data_t g_boat;

void boat_data_init(void);
void boat_data_lock(void);
void boat_data_unlock(void);
void boat_data_get(boat_data_t *out);   /* trådsäker kopia */
