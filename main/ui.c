/*
 * Båtpanel — LVGL 9-gränssnitt för VIEWE UEP4S070H1024V600C-WBA (ESP32-P4, 7", 1024x600)
 *
 * Skärmen: topprad 56 px, innehåll 472 px, flikrad 72 px.
 * Flikar: Navigering · Energi · Tankar · Resa & logg. Nattläge i toppraden.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "lvgl.h"
#include "nvs.h"
#include "sdkconfig.h"
#include <stdlib.h>
#include "esp_system.h"
#include "boat_data.h"
#include "settings.h"
#include "ui.h"

/* ---------- Typsnitt ----------
 * LVGL:s inbyggda Montserrat saknar å/ä/ö/°. Lägg genererade typsnitt i main/fonts/
 * (se README) så används de automatiskt. Annars ersätts å/ä/ö med a/a/o.            */
#ifdef BOAT_CUSTOM_FONTS
LV_FONT_DECLARE(boat_font_16);
LV_FONT_DECLARE(boat_font_28);
LV_FONT_DECLARE(boat_font_56);
#define F_SMALL (&boat_font_16)
#define F_MID   (&boat_font_28)
#define F_BIG   (&boat_font_56)
#else
#define F_SMALL (&lv_font_montserrat_16)
#define F_MID   (&lv_font_montserrat_28)
#define F_BIG   (&lv_font_montserrat_48)
#endif

#define TX_BUF 3000
static const char *tx(const char *s)
{
#ifdef BOAT_CUSTOM_FONTS
    return s;
#else
    static char buf[2][TX_BUF];
    static int n;
    n ^= 1;
    char *o = buf[n];
    size_t i = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p && i < TX_BUF - 1; p++) {
        if (*p == 0xC3 && p[1]) {                 /* Ä Å Ö ä å ö */
            unsigned char c = *++p;
            o[i++] = (c == 0x84 || c == 0x85) ? 'A' : (c == 0x96) ? 'O'
                   : (c == 0xA4 || c == 0xA5) ? 'a' : (c == 0xB6) ? 'o' : '?';
        } else if (*p == 0xC2 && p[1]) {          /* · och ° */
            unsigned char c = *++p;
            if (c == 0xB7) o[i++] = '-';
        } else {
            o[i++] = (char)*p;
        }
    }
    o[i] = 0;
    return o;
#endif
}

/* Sätt text bara om den ändrats (sparar omritning) */
static void lbl_set(lv_obj_t *l, const char *s)
{
    const char *t = tx(s);
    if (strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t);
}

static char *num(char *b, size_t n, float v, int dec)
{
    if (isnan(v)) snprintf(b, n, "-");
    else snprintf(b, n, "%.*f", dec, v);
    return b;
}
static char *deg3(char *b, size_t n, float v)
{
    if (isnan(v)) snprintf(b, n, "-");
    else snprintf(b, n, "%03d", ((int)lroundf(v)) % 360);
    return b;
}
static char *fmt_pos(char *b, size_t n, double lat, double lon)
{
    if (isnan(lat) || isnan(lon)) { snprintf(b, n, "--"); return b; }
    double a = fabs(lat), o = fabs(lon);
    snprintf(b, n, "%d°%06.3f'%c  %d°%06.3f'%c",
             (int)a, (a - (int)a) * 60, lat >= 0 ? 'N' : 'S',
             (int)o, (o - (int)o) * 60, lon >= 0 ? 'E' : 'W');
    return b;
}

/* ---------- Färger: dag & natt (rött, bevarar mörkerseendet) ---------- */
typedef struct { uint32_t bg, panel, panel2, line, text, muted, accent, ok, warn, bad; } palette_t;
static const palette_t DAY   = {0x0b1622, 0x13243a, 0x1a3150, 0x25446b, 0xe8f1fb, 0x8aa4c2, 0x3fb6ff, 0x41d18a, 0xffb347, 0xff5d5d};
static const palette_t NIGHT = {0x000000, 0x120000, 0x1c0000, 0x3a0000, 0xff4040, 0xa02020, 0xff3030, 0xd02020, 0xff5030, 0xff0000};
static const palette_t *P = &DAY;
#define C(x) lv_color_hex(P->x)

/* ---------- Sparat i NVS ---------- */
#define LOG_MAX 20
typedef struct { char t[16]; char txt[112]; } log_entry_t;
typedef struct { uint8_t night; uint16_t depth_alarm_dm; float trip_nm; uint32_t trip_s; } state_t;
static state_t S = {0, 25, 0, 0};
static log_entry_t s_log[LOG_MAX];
static size_t s_log_n;
static const uint16_t DEPTH_STEPS[] = {15, 20, 25, 30, 40, 50};   /* decimeter */

static void persist_load(void)
{
    nvs_handle_t h;
    if (nvs_open("boat", NVS_READONLY, &h) != ESP_OK) return;
    state_t tmp; size_t sz = sizeof tmp;
    if (nvs_get_blob(h, "state", &tmp, &sz) == ESP_OK && sz == sizeof tmp) S = tmp;
    sz = sizeof s_log;
    if (nvs_get_blob(h, "log", s_log, &sz) == ESP_OK) s_log_n = sz / sizeof(log_entry_t);
    nvs_close(h);
}
static void persist_save(bool with_log)
{
    nvs_handle_t h;
    if (nvs_open("boat", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_blob(h, "state", &S, sizeof S);
    if (with_log) nvs_set_blob(h, "log", s_log, s_log_n * sizeof(log_entry_t));
    nvs_commit(h);
    nvs_close(h);
}

/* ---------- Stilar ---------- */
static lv_style_t st_card, st_title, st_value, st_unit, st_sub, st_mid, st_btn, st_btn_primary,
                  st_bar_bg, st_topbar, st_tabbar, st_tabbtn, st_tabbtn_on;

static void styles_init(void)
{
    lv_style_init(&st_card);
    lv_style_set_bg_opa(&st_card, LV_OPA_COVER);
    lv_style_set_border_width(&st_card, 1);
    lv_style_set_radius(&st_card, 14);
    lv_style_set_pad_all(&st_card, 14);

    lv_style_init(&st_title);  lv_style_set_text_font(&st_title, F_SMALL); lv_style_set_text_letter_space(&st_title, 1);
    lv_style_init(&st_value);  lv_style_set_text_font(&st_value, F_BIG);
    lv_style_init(&st_unit);   lv_style_set_text_font(&st_unit, F_MID);
    lv_style_init(&st_sub);    lv_style_set_text_font(&st_sub, F_SMALL);
    lv_style_init(&st_mid);    lv_style_set_text_font(&st_mid, F_MID);

    lv_style_init(&st_btn);
    lv_style_set_radius(&st_btn, 12);
    lv_style_set_border_width(&st_btn, 1);
    lv_style_set_shadow_width(&st_btn, 0);
    lv_style_set_text_font(&st_btn, F_SMALL);
    lv_style_init(&st_btn_primary);
    lv_style_set_radius(&st_btn_primary, 12);
    lv_style_set_border_width(&st_btn_primary, 0);
    lv_style_set_shadow_width(&st_btn_primary, 0);
    lv_style_set_text_font(&st_btn_primary, F_SMALL);

    lv_style_init(&st_bar_bg);
    lv_style_set_bg_opa(&st_bar_bg, LV_OPA_COVER);
    lv_style_set_border_width(&st_bar_bg, 2);
    lv_style_set_radius(&st_bar_bg, 9);

    lv_style_init(&st_topbar);
    lv_style_set_bg_opa(&st_topbar, LV_OPA_COVER);
    lv_style_set_border_side(&st_topbar, LV_BORDER_SIDE_BOTTOM);
    lv_style_set_border_width(&st_topbar, 1);

    lv_style_init(&st_tabbar);
    lv_style_set_bg_opa(&st_tabbar, LV_OPA_COVER);
    lv_style_set_border_side(&st_tabbar, LV_BORDER_SIDE_TOP);
    lv_style_set_border_width(&st_tabbar, 1);
    lv_style_set_pad_all(&st_tabbar, 8);
    lv_style_set_pad_column(&st_tabbar, 8);

    lv_style_init(&st_tabbtn);
    lv_style_set_bg_opa(&st_tabbtn, LV_OPA_TRANSP);
    lv_style_set_radius(&st_tabbtn, 12);
    lv_style_set_border_width(&st_tabbtn, 0);
    lv_style_set_text_font(&st_tabbtn, F_MID);
    lv_style_init(&st_tabbtn_on);
    lv_style_set_bg_opa(&st_tabbtn_on, LV_OPA_COVER);
    lv_style_set_border_width(&st_tabbtn_on, 1);
}

/* ---------- Widgets ---------- */
static struct {
    lv_obj_t *pos, *dot, *status, *clock, *night_lbl;
    lv_obj_t *sog, *stw, *cog, *hdg, *depth, *depth_card, *depth_sub, *wtemp, *atemp;
    lv_obj_t *scale, *needle, *boat, *arc_port, *arc_stbd, *aws, *awa;
    lv_obj_t *soc, *volt_h, *bar_h, *sub_h, *volt_s, *bar_s, *solar, *solar_sub, *load, *pressure, *rpm, *rpm_sub;
    lv_obj_t *tank_bar[4], *tank_val[4];
    lv_obj_t *trip_dist, *trip_time, *trip_avg, *log_lbl, *depth_btn_lbl;
} W;

static lv_point_precise_t s_needle_pts[2];
static lv_point_precise_t s_boat_pts[] = {
    {150, 98}, {166, 140}, {166, 198}, {150, 212}, {134, 198}, {134, 140}, {150, 98}
};

static lv_obj_t *card(lv_obj_t *par, int x, int y, int w, int h, const char *title)
{
    lv_obj_t *c = lv_obj_create(par);
    lv_obj_remove_style_all(c);
    lv_obj_add_style(c, &st_card, 0);
    lv_obj_set_pos(c, x, y);
    lv_obj_set_size(c, w, h);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    if (title) {
        lv_obj_t *l = lv_label_create(c);
        lv_obj_add_style(l, &st_title, 0);
        lv_label_set_text(l, tx(title));
    }
    return c;
}

/* Stort värde + enhet, nederkant av kortet. Returnerar värdelabeln. */
static lv_obj_t *value_row(lv_obj_t *c, const char *unit, int y_ofs)
{
    lv_obj_t *row = lv_obj_create(c);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_align(row, LV_ALIGN_BOTTOM_LEFT, 0, y_ofs);
    lv_obj_t *v = lv_label_create(row);
    lv_obj_add_style(v, &st_value, 0);
    lv_label_set_text(v, "-");
    if (unit) {
        lv_obj_t *u = lv_label_create(row);
        lv_obj_add_style(u, &st_unit, 0);
        lv_obj_add_style(u, &st_title, 0);
        lv_obj_set_style_text_font(u, F_MID, 0);
        lv_obj_set_style_pad_bottom(u, 6, 0);
        lv_label_set_text(u, tx(unit));
    }
    return v;
}

static lv_obj_t *sub_label(lv_obj_t *c)
{
    lv_obj_t *l = lv_label_create(c);
    lv_obj_add_style(l, &st_sub, 0);
    lv_obj_add_style(l, &st_title, 0);
    lv_label_set_text(l, "");
    lv_obj_align(l, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    return l;
}

static lv_obj_t *mk_bar(lv_obj_t *c, int w, int h)
{
    lv_obj_t *b = lv_bar_create(c);
    lv_obj_add_style(b, &st_bar_bg, LV_PART_MAIN);
    lv_obj_set_style_radius(b, 7, LV_PART_INDICATOR);
    lv_bar_set_range(b, 0, 100);
    lv_obj_set_size(b, w, h);
    return b;
}

static void bar_set(lv_obj_t *b, float ratio)
{
    int v = isnan(ratio) ? 0 : (int)lroundf(fminf(1.f, fmaxf(0.f, ratio)) * 100);
    if (lv_bar_get_value(b) != v) lv_bar_set_value(b, v, LV_ANIM_ON);
    uint32_t col = isnan(ratio) ? P->muted : ratio < .2f ? P->bad : ratio < .4f ? P->warn : P->ok;
    lv_obj_set_style_bg_color(b, lv_color_hex(col), LV_PART_INDICATOR);
}

/* ---------- Färger på allt ---------- */
static const uint32_t TANK_DAY[4] = {0x3fb6ff, 0xffb347, 0x8aa4c2, 0x8a6a3f};

static void apply_palette(void)
{
    P = S.night ? &NIGHT : &DAY;
    lv_obj_set_style_bg_color(lv_screen_active(), C(bg), 0);

    lv_style_set_bg_color(&st_card, C(panel));
    lv_style_set_border_color(&st_card, C(line));
    lv_style_set_text_color(&st_card, C(text));
    lv_style_set_text_color(&st_title, C(muted));
    lv_style_set_text_color(&st_value, C(text));
    lv_style_set_text_color(&st_mid, C(text));

    lv_style_set_bg_color(&st_btn, C(panel2));
    lv_style_set_border_color(&st_btn, C(line));
    lv_style_set_text_color(&st_btn, C(text));
    lv_style_set_bg_color(&st_btn_primary, C(accent));
    lv_style_set_text_color(&st_btn_primary, C(bg));

    lv_style_set_bg_color(&st_bar_bg, C(panel2));
    lv_style_set_border_color(&st_bar_bg, C(line));

    lv_style_set_bg_color(&st_topbar, C(panel));
    lv_style_set_border_color(&st_topbar, C(line));
    lv_style_set_text_color(&st_topbar, C(text));
    lv_style_set_bg_color(&st_tabbar, C(panel));
    lv_style_set_border_color(&st_tabbar, C(line));
    lv_style_set_text_color(&st_tabbtn, C(muted));
    lv_style_set_bg_color(&st_tabbtn_on, C(panel2));
    lv_style_set_border_color(&st_tabbtn_on, C(line));
    lv_style_set_text_color(&st_tabbtn_on, C(text));

    /* Vindmätare */
    lv_obj_set_style_arc_color(W.scale, C(line), LV_PART_MAIN);
    lv_obj_set_style_line_color(W.scale, C(muted), LV_PART_INDICATOR);
    lv_obj_set_style_line_color(W.scale, C(muted), LV_PART_ITEMS);
    lv_obj_set_style_text_color(W.scale, C(muted), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(W.arc_port, C(bad), LV_PART_MAIN);
    lv_obj_set_style_arc_color(W.arc_stbd, C(ok), LV_PART_MAIN);
    lv_obj_set_style_line_color(W.needle, C(accent), 0);
    lv_obj_set_style_line_color(W.boat, C(muted), 0);

    for (int i = 0; i < 4; i++)
        lv_obj_set_style_bg_color(W.tank_bar[i], S.night ? C(accent) : lv_color_hex(TANK_DAY[i]), LV_PART_INDICATOR);

    lv_label_set_text(W.night_lbl, S.night ? "Dag" : "Natt");
    lv_obj_report_style_change(NULL);
}

/* ---------- Händelser ---------- */
static void render_log(void)
{
    static char b[LOG_MAX * 136];
    size_t n = 0;
    b[0] = 0;
    for (int i = (int)s_log_n - 1; i >= 0 && n < sizeof b; i--)
        n += snprintf(b + n, sizeof b - n, "%s   %s\n", s_log[i].t, s_log[i].txt);
    lbl_set(W.log_lbl, s_log_n ? b : "Inga poster ännu");
}

static void on_log(lv_event_t *e)
{
    (void)e;
    boat_data_t d; boat_data_get(&d);
    if (s_log_n == LOG_MAX) { memmove(s_log, s_log + 1, sizeof(log_entry_t) * (LOG_MAX - 1)); s_log_n--; }
    log_entry_t *le = &s_log[s_log_n++];

    time_t now = time(NULL); struct tm tm; localtime_r(&now, &tm);
    if (tm.tm_year + 1900 >= 2024) strftime(le->t, sizeof le->t, "%d/%m %H:%M", &tm);
    else snprintf(le->t, sizeof le->t, "--");

    char p[48], a[12], b[12], c[12], dd[12];
    snprintf(le->txt, sizeof le->txt, "%s · SOG %s kn · COG %s° · Vind %s kn · Djup %s m",
             fmt_pos(p, sizeof p, d.lat, d.lon), num(a, sizeof a, d.sog, 1), deg3(b, sizeof b, d.cog),
             num(c, sizeof c, d.tws, 1), num(dd, sizeof dd, d.depth, 1));
    persist_save(true);
    render_log();
}

static void on_trip_reset(lv_event_t *e)
{
    (void)e;
    S.trip_nm = 0; S.trip_s = 0;
    persist_save(false);
}

static void on_depth_alarm(lv_event_t *e)
{
    (void)e;
    size_t n = sizeof DEPTH_STEPS / sizeof DEPTH_STEPS[0], i = 0;
    while (i < n && DEPTH_STEPS[i] != S.depth_alarm_dm) i++;
    S.depth_alarm_dm = DEPTH_STEPS[(i + 1) % n];
    persist_save(false);
    char b[40]; snprintf(b, sizeof b, "Djuplarm: %.1f m", S.depth_alarm_dm / 10.0f);
    lbl_set(W.depth_btn_lbl, b);
}

static void on_night(lv_event_t *e)
{
    (void)e;
    S.night = !S.night;
    persist_save(false);
    apply_palette();
}

/* ---------- Inställningar (WiFi, Signal K) på skärmen ---------- */
static lv_obj_t *s_set_ov, *s_kb, *s_ta[5];

#ifdef BOAT_CUSTOM_FONTS
/* Svenskt tangentbord: som LVGL:s standard men med å efter p och ö, ä efter l.
 * Texterna "ABC", "abc", "1#" och symbolerna känns igen av lv_keyboard för lägesbyte. */
#define KB_FN (LV_BUTTONMATRIX_CTRL_NO_REPEAT | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_CHECKED)
static const char *const KB_SV_LOWER[] = {
    "1#", "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "å", LV_SYMBOL_BACKSPACE, "\n",
    "ABC", "a", "s", "d", "f", "g", "h", "j", "k", "l", "ö", "ä", LV_SYMBOL_NEW_LINE, "\n",
    "_", "-", "z", "x", "c", "v", "b", "n", "m", ".", ",", ":", "\n",
    LV_SYMBOL_KEYBOARD, LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""
};
static const char *const KB_SV_UPPER[] = {
    "1#", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Å", LV_SYMBOL_BACKSPACE, "\n",
    "abc", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Ö", "Ä", LV_SYMBOL_NEW_LINE, "\n",
    "_", "-", "Z", "X", "C", "V", "B", "N", "M", ".", ",", ":", "\n",
    LV_SYMBOL_KEYBOARD, LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""
};
static const lv_buttonmatrix_ctrl_t KB_SV_CTRL[] = {
    KB_FN | 5, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, LV_BUTTONMATRIX_CTRL_CHECKED | 7,
    KB_FN | 6, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, LV_BUTTONMATRIX_CTRL_CHECKED | 7,
    LV_BUTTONMATRIX_CTRL_CHECKED | 1, LV_BUTTONMATRIX_CTRL_CHECKED | 1, 1, 1, 1, 1, 1, 1, 1,
    LV_BUTTONMATRIX_CTRL_CHECKED | 1, LV_BUTTONMATRIX_CTRL_CHECKED | 1, LV_BUTTONMATRIX_CTRL_CHECKED | 1,
    KB_FN | 2, LV_BUTTONMATRIX_CTRL_CHECKED | 2, 6, LV_BUTTONMATRIX_CTRL_CHECKED | 2, KB_FN | 2
};
#endif

static void on_ta_focus(lv_event_t *e)
{
    lv_obj_t *ta = lv_event_get_target_obj(e);
    lv_keyboard_set_textarea(s_kb, ta);
    lv_keyboard_set_mode(s_kb, ta == s_ta[4] ? LV_KEYBOARD_MODE_NUMBER : LV_KEYBOARD_MODE_TEXT_LOWER);
}

static void on_set_cancel(lv_event_t *e)
{
    (void)e;
    lv_obj_delete_async(s_set_ov);
    s_set_ov = NULL;
}

static void on_set_save(lv_event_t *e)
{
    (void)e;
    boat_settings_t s;
    settings_load(&s);
    strlcpy(s.name, lv_textarea_get_text(s_ta[0]), sizeof s.name);
    strlcpy(s.ssid, lv_textarea_get_text(s_ta[1]), sizeof s.ssid);
    strlcpy(s.pass, lv_textarea_get_text(s_ta[2]), sizeof s.pass);
    strlcpy(s.host, lv_textarea_get_text(s_ta[3]), sizeof s.host);
    int port = atoi(lv_textarea_get_text(s_ta[4]));
    s.port = (port > 0 && port < 65536) ? (uint16_t)port : 3000;
    settings_save(&s);
    esp_restart();   /* starta om med de nya inställningarna */
}

static lv_obj_t *ov_button(lv_obj_t *ov, const char *txt, bool primary, int x, int w, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_button_create(ov);
    lv_obj_add_style(b, primary ? &st_btn_primary : &st_btn, 0);
    lv_obj_set_pos(b, x, 8);
    lv_obj_set_size(b, w, 46);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, tx(txt));
    lv_obj_center(l);
    return b;
}

static void on_settings(lv_event_t *e)
{
    (void)e;
    if (s_set_ov) return;
    boat_settings_t s;
    settings_load(&s);

    lv_obj_t *ov = lv_obj_create(lv_layer_top());
    s_set_ov = ov;
    lv_obj_remove_style_all(ov);
    lv_obj_set_size(ov, 1024, 600);
    lv_obj_set_style_bg_color(ov, C(bg), 0);
    lv_obj_set_style_bg_opa(ov, LV_OPA_COVER, 0);
    lv_obj_add_flag(ov, LV_OBJ_FLAG_CLICKABLE);      /* blockera tryck på panelen under */
    lv_obj_remove_flag(ov, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = lv_label_create(ov);
    lv_obj_add_style(title, &st_mid, 0);
    lv_label_set_text(title, tx("Inställningar"));
    lv_obj_set_pos(title, 20, 14);
    ov_button(ov, "Avbryt", false, 700, 140, on_set_cancel);
    ov_button(ov, "Spara & starta om", true, 852, 160, on_set_save);

    char port[8];
    snprintf(port, sizeof port, "%u", (unsigned)s.port);
    const struct { const char *lbl; int x, y, max; const char *val; } fld[5] = {
        {"Båtens namn",          20,  64, sizeof s.name - 1, s.name},
        {"WiFi-nätverk (SSID)",  20, 146, sizeof s.ssid - 1, s.ssid},
        {"WiFi-lösenord",        20, 228, sizeof s.pass - 1, s.pass},
        {"Signal K-server (IP)", 534, 64, sizeof s.host - 1, s.host},
        {"Signal K-port",        534, 146, 5,                port},
    };
    for (int i = 0; i < 5; i++) {
        lv_obj_t *l = lv_label_create(ov);
        lv_obj_add_style(l, &st_title, 0);
        lv_label_set_text(l, tx(fld[i].lbl));
        lv_obj_set_pos(l, fld[i].x, fld[i].y);

        lv_obj_t *ta = lv_textarea_create(ov);
        s_ta[i] = ta;
        lv_textarea_set_one_line(ta, true);
        lv_textarea_set_max_length(ta, fld[i].max);
        if (i == 2) lv_textarea_set_password_mode(ta, true);
        if (i == 4) lv_textarea_set_accepted_chars(ta, "0123456789");
        lv_textarea_set_text(ta, fld[i].val);
        lv_obj_set_size(ta, 470, 48);
        lv_obj_set_pos(ta, fld[i].x, fld[i].y + 22);
        lv_obj_set_style_text_font(ta, F_SMALL, 0);
        lv_obj_set_style_bg_color(ta, C(panel2), 0);
        lv_obj_set_style_border_color(ta, C(line), 0);
        lv_obj_set_style_text_color(ta, C(text), 0);
        lv_obj_add_event_cb(ta, on_ta_focus, LV_EVENT_FOCUSED, NULL);
    }

    lv_obj_t *hint = lv_label_create(ov);
    lv_obj_add_style(hint, &st_sub, 0);
    lv_obj_add_style(hint, &st_title, 0);
    lv_label_set_text(hint, tx("Lämna WiFi eller server tom för simulerad data.\nSkärmen startar om när du sparar."));
    lv_obj_set_pos(hint, 534, 240);

    s_kb = lv_keyboard_create(ov);
    lv_obj_set_size(s_kb, 1024, 290);
    lv_obj_align(s_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
#ifdef BOAT_CUSTOM_FONTS
    /* Svensk layout med å, ä, ö. Typsnittet har å/ä/ö; LVGL-symbolerna (radera, OK ...)
     * hämtas från inbyggda Montserrat via fallback. */
    static lv_font_t kb_font;
    kb_font = boat_font_16;
    kb_font.fallback = &lv_font_montserrat_16;
    lv_obj_set_style_text_font(s_kb, &kb_font, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_kb, &kb_font, LV_PART_ITEMS);
    lv_keyboard_set_map(s_kb, LV_KEYBOARD_MODE_TEXT_LOWER, KB_SV_LOWER, KB_SV_CTRL);
    lv_keyboard_set_map(s_kb, LV_KEYBOARD_MODE_TEXT_UPPER, KB_SV_UPPER, KB_SV_CTRL);
#else
    /* Tangenterna använder LVGL-symboler (radera, OK ...) som bara finns i de inbyggda typsnitten */
    lv_obj_set_style_text_font(s_kb, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_kb, &lv_font_montserrat_16, LV_PART_ITEMS);
#endif
    lv_keyboard_set_textarea(s_kb, s_ta[1]);
}

/* ---------- Uppdatering ---------- */
static void refresh_cb(lv_timer_t *t)
{
    (void)t;
    static bool blink;
    blink = !blink;
    boat_data_t d; boat_data_get(&d);
    char b[128], n1[16], n2[16], n3[16];

    /* Topprad */
    lbl_set(W.pos, fmt_pos(b, sizeof b, d.lat, d.lon));
    const char *st; uint32_t dc;
    switch (d.link) {
    case LINK_OK:         st = "Signal K";    dc = P->ok;   break;
    case LINK_CONNECTING: st = "Ansluter...";  dc = P->warn; break;
    case LINK_NO_WIFI:    st = "Ingen WiFi";  dc = P->bad;  break;
    default:              st = "Simulering";  dc = P->warn; break;
    }
    lbl_set(W.status, st);
    lv_obj_set_style_bg_color(W.dot, lv_color_hex(dc), 0);

    /* Navigering */
    lbl_set(W.sog, num(n1, sizeof n1, d.sog, 1));
    snprintf(b, sizeof b, "STW %s kn", num(n1, sizeof n1, d.stw, 1)); lbl_set(W.stw, b);
    lbl_set(W.cog, deg3(n1, sizeof n1, d.cog));
    snprintf(b, sizeof b, "Kompass %s°M", deg3(n1, sizeof n1, d.hdg)); lbl_set(W.hdg, b);
    lbl_set(W.wtemp, num(n1, sizeof n1, d.wtemp, 1));
    snprintf(b, sizeof b, "Luft %s °C", num(n1, sizeof n1, d.atemp, 1)); lbl_set(W.atemp, b);

    float alarm_m = S.depth_alarm_dm / 10.0f;
    lbl_set(W.depth, num(n1, sizeof n1, d.depth, 1));
    snprintf(b, sizeof b, "Larm under %.1f m", alarm_m); lbl_set(W.depth_sub, b);
    if (!isnan(d.depth) && d.depth < alarm_m) {
        lv_obj_set_style_border_color(W.depth_card, C(bad), 0);
        lv_obj_set_style_border_width(W.depth_card, 3, 0);
        lv_obj_set_style_bg_color(W.depth_card, blink ? C(panel2) : C(panel), 0);
        lv_obj_set_style_text_color(W.depth, C(bad), 0);
    } else {
        lv_obj_remove_local_style_prop(W.depth_card, LV_STYLE_BORDER_COLOR, 0);
        lv_obj_remove_local_style_prop(W.depth_card, LV_STYLE_BORDER_WIDTH, 0);
        lv_obj_remove_local_style_prop(W.depth_card, LV_STYLE_BG_COLOR, 0);
        lv_obj_remove_local_style_prop(W.depth, LV_STYLE_TEXT_COLOR, 0);
    }

    /* Vind: 0° = rakt fram, medurs positivt */
    if (isnan(d.awa)) {
        lv_obj_add_flag(W.needle, LV_OBJ_FLAG_HIDDEN);
        snprintf(b, sizeof b, "AWA -  ·  TWS %s kn", num(n2, sizeof n2, d.tws, 1));
    } else {
        float a = d.awa * (float)M_PI / 180.f;
        s_needle_pts[0].x = (lv_value_precise_t)(150 + 72 * sinf(a));
        s_needle_pts[0].y = (lv_value_precise_t)(150 - 72 * cosf(a));
        s_needle_pts[1].x = (lv_value_precise_t)(150 + 136 * sinf(a));
        s_needle_pts[1].y = (lv_value_precise_t)(150 - 136 * cosf(a));
        lv_line_set_points(W.needle, s_needle_pts, 2);
        lv_obj_remove_flag(W.needle, LV_OBJ_FLAG_HIDDEN);
        snprintf(b, sizeof b, "AWA %s %d°  ·  TWS %s kn", d.awa < 0 ? "B" : "S",
                 (int)lroundf(fabsf(d.awa)), num(n2, sizeof n2, d.tws, 1));
    }
    lbl_set(W.awa, b);
    lbl_set(W.aws, num(n1, sizeof n1, d.aws, 1));

    /* Energi */
    lbl_set(W.soc, isnan(d.soc) ? "-" : (snprintf(n1, sizeof n1, "%d", (int)lroundf(d.soc * 100)), n1));
    snprintf(b, sizeof b, "%s V", num(n1, sizeof n1, d.volt_h, 2)); lbl_set(W.volt_h, b);
    bar_set(W.bar_h, d.soc);
    const char *ttg = "-";
    char ttgb[24];
    if (!isnan(d.soc) && !isnan(d.curr_h)) {
        if (d.curr_h < -0.1f) {
            float h = d.soc * CONFIG_BOAT_BATTERY_AH / -d.curr_h;
            snprintf(ttgb, sizeof ttgb, "%d h %02d min", (int)h, (int)((h - (int)h) * 60));
            ttg = ttgb;
        } else if (d.curr_h > 0.1f) ttg = "laddar";
    }
    snprintf(b, sizeof b, "Ström %s A  ·  Räcker ca %s", num(n1, sizeof n1, d.curr_h, 1), ttg); lbl_set(W.sub_h, b);

    lbl_set(W.volt_s, num(n1, sizeof n1, d.volt_s, 2));
    bar_set(W.bar_s, isnan(d.volt_s) ? NAN : (d.volt_s - 11.8f) / 1.0f);

    lbl_set(W.solar, num(n1, sizeof n1, d.solar, 0));
    snprintf(b, sizeof b, "Idag %s Wh", num(n1, sizeof n1, d.solar_day, 0)); lbl_set(W.solar_sub, b);
    float load = NAN;
    if (!isnan(d.volt_h) && !isnan(d.curr_h))
        load = fmaxf(0.f, (isnan(d.solar) ? 0.f : d.solar) - d.volt_h * d.curr_h);
    lbl_set(W.load, num(n1, sizeof n1, load, 0));
    lbl_set(W.pressure, num(n1, sizeof n1, d.pressure, 0));
    lbl_set(W.rpm, num(n1, sizeof n1, d.rpm, 0));
    snprintf(b, sizeof b, "Motortimmar %s", num(n1, sizeof n1, d.eng_hours, 1)); lbl_set(W.rpm_sub, b);

    /* Tankar */
    float tanks[4] = {d.water, d.fuel, d.grey, d.black};
    for (int i = 0; i < 4; i++) {
        int v = isnan(tanks[i]) ? 0 : (int)lroundf(tanks[i] * 100);
        if (lv_bar_get_value(W.tank_bar[i]) != v) lv_bar_set_value(W.tank_bar[i], v, LV_ANIM_ON);
        if (isnan(tanks[i])) lbl_set(W.tank_val[i], "-");
        else { snprintf(n1, sizeof n1, "%d", v); lbl_set(W.tank_val[i], n1); }
    }

    /* Resa */
    lbl_set(W.trip_dist, num(n1, sizeof n1, S.trip_nm, 1));
    snprintf(n2, sizeof n2, "%u:%02u", (unsigned)(S.trip_s / 3600), (unsigned)(S.trip_s / 60 % 60));
    lbl_set(W.trip_time, n2);
    lbl_set(W.trip_avg, S.trip_s > 60 ? num(n3, sizeof n3, S.trip_nm / (S.trip_s / 3600.f), 1) : "0.0");
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    time_t now = time(NULL); struct tm tm; localtime_r(&now, &tm);
    char b[8];
    if (tm.tm_year + 1900 >= 2024) strftime(b, sizeof b, "%H:%M", &tm);
    else snprintf(b, sizeof b, "--:--");
    lbl_set(W.clock, b);

    boat_data_t d; boat_data_get(&d);
    if (!isnan(d.sog) && d.sog > 0.5f) {
        S.trip_nm += d.sog / 3600.f;
        S.trip_s++;
        if (S.trip_s % 60 == 0) persist_save(false);   /* var minut under gång */
    }
}

/* ---------- Bygg sidor ---------- */
static void build_topbar(lv_obj_t *scr)
{
    lv_obj_t *top = lv_obj_create(scr);
    lv_obj_remove_style_all(top);
    lv_obj_add_style(top, &st_topbar, 0);
    lv_obj_set_size(top, 1024, 56);
    lv_obj_set_pos(top, 0, 0);
    lv_obj_remove_flag(top, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(top, 18, 0);
    lv_obj_set_style_pad_column(top, 14, 0);

    boat_settings_t cfg;
    settings_load(&cfg);
    lv_obj_t *name = lv_label_create(top);
    lv_obj_add_style(name, &st_mid, 0);
    lv_label_set_text(name, tx(cfg.name));

    lv_obj_t *sp = lv_obj_create(top);
    lv_obj_remove_style_all(sp);
    lv_obj_set_height(sp, 1);
    lv_obj_set_flex_grow(sp, 1);

    W.pos = lv_label_create(top);    lv_obj_add_style(W.pos, &st_sub, 0);    lv_obj_add_style(W.pos, &st_title, 0);
    W.dot = lv_obj_create(top);
    lv_obj_remove_style_all(W.dot);
    lv_obj_set_size(W.dot, 12, 12);
    lv_obj_set_style_radius(W.dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(W.dot, LV_OPA_COVER, 0);
    W.status = lv_label_create(top); lv_obj_add_style(W.status, &st_sub, 0); lv_obj_add_style(W.status, &st_title, 0);
    W.clock = lv_label_create(top);  lv_obj_add_style(W.clock, &st_mid, 0);

    lv_obj_t *sb = lv_button_create(top);
    lv_obj_add_style(sb, &st_btn, 0);
    lv_obj_set_size(sb, 140, 42);
    lv_obj_add_event_cb(sb, on_settings, LV_EVENT_CLICKED, NULL);
    lv_obj_t *sl = lv_label_create(sb);
    lv_label_set_text(sl, tx("Inställningar"));
    lv_obj_center(sl);

    lv_obj_t *nb = lv_button_create(top);
    lv_obj_add_style(nb, &st_btn, 0);
    lv_obj_set_size(nb, 84, 42);
    lv_obj_add_event_cb(nb, on_night, LV_EVENT_CLICKED, NULL);
    W.night_lbl = lv_label_create(nb);
    lv_obj_center(W.night_lbl);
}

static lv_obj_t *add_tab(lv_obj_t *tv, const char *name)
{
    lv_obj_t *t = lv_tabview_add_tab(tv, tx(name));
    lv_obj_set_style_pad_all(t, 12, 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_TRANSP, 0);
    lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
    return t;
}

/* Innehållsytan per flik: 1000 x 448 px efter marginaler */
static void build_nav(lv_obj_t *t)
{
    lv_obj_t *c;
    c = card(t, 0, 0, 308, 218, "FART (SOG)");     W.sog = value_row(c, "kn", -26);  W.stw = sub_label(c);
    c = card(t, 0, 230, 308, 218, "KURS (COG)");   W.cog = value_row(c, "°", -26);   W.hdg = sub_label(c);
    c = card(t, 692, 0, 308, 218, "DJUP");         W.depth_card = c; W.depth = value_row(c, "m", -26); W.depth_sub = sub_label(c);
    c = card(t, 692, 230, 308, 218, "VATTENTEMP"); W.wtemp = value_row(c, "°C", -26); W.atemp = sub_label(c);

    /* Vindmätare */
    c = card(t, 320, 0, 360, 448, "VIND (SKENBAR)");
    lv_obj_t *box = lv_obj_create(c);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, 300, 300);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 24);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    W.scale = lv_scale_create(box);
    lv_obj_set_size(W.scale, 300, 300);
    lv_obj_center(W.scale);
    lv_scale_set_mode(W.scale, LV_SCALE_MODE_ROUND_INNER);
    lv_scale_set_range(W.scale, -180, 180);
    lv_scale_set_angle_range(W.scale, 360);
    lv_scale_set_rotation(W.scale, 90);          /* -180 nere, 0 uppe */
    lv_scale_set_total_tick_count(W.scale, 37);  /* var 10:e grad */
    lv_scale_set_major_tick_every(W.scale, 3);   /* siffra var 30:e grad */
    lv_scale_set_label_show(W.scale, true);
    static const char *wind_labels[] = {"180", "150", "120", "90", "60", "30", "0",
                                        "30", "60", "90", "120", "150", "", NULL};
    lv_scale_set_text_src(W.scale, wind_labels);
    lv_obj_set_style_bg_opa(W.scale, LV_OPA_TRANSP, 0);
    lv_obj_set_style_arc_width(W.scale, 2, LV_PART_MAIN);
    lv_obj_set_style_length(W.scale, 14, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(W.scale, 3, LV_PART_INDICATOR);
    lv_obj_set_style_length(W.scale, 8, LV_PART_ITEMS);
    lv_obj_set_style_line_width(W.scale, 1, LV_PART_ITEMS);
    lv_obj_set_style_text_font(W.scale, F_SMALL, LV_PART_INDICATOR);

    /* Röd (babord) och grön (styrbord) kryss-sektor 20–60°. Arc-vinklar: 0 = kl 3, 270 = rakt upp */
    lv_obj_t **arcs[2] = {&W.arc_port, &W.arc_stbd};
    const int angles[2][2] = {{210, 250}, {290, 330}};
    for (int i = 0; i < 2; i++) {
        lv_obj_t *a = lv_arc_create(box);
        lv_obj_remove_style_all(a);
        lv_obj_set_size(a, 300, 300);
        lv_obj_center(a);
        lv_arc_set_bg_angles(a, angles[i][0], angles[i][1]);
        lv_obj_set_style_arc_width(a, 10, LV_PART_MAIN);
        lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_arc_opa(a, LV_OPA_TRANSP, LV_PART_INDICATOR);
        lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
        *arcs[i] = a;
    }

    W.boat = lv_line_create(box);
    lv_obj_set_size(W.boat, 300, 300);
    lv_line_set_points(W.boat, s_boat_pts, sizeof s_boat_pts / sizeof s_boat_pts[0]);
    lv_obj_set_style_line_width(W.boat, 2, 0);

    W.needle = lv_line_create(box);
    lv_obj_set_size(W.needle, 300, 300);
    lv_obj_set_style_line_width(W.needle, 7, 0);
    lv_obj_set_style_line_rounded(W.needle, true, 0);
    lv_obj_add_flag(W.needle, LV_OBJ_FLAG_HIDDEN);

    W.aws = value_row(c, "kn AWS", -26);
    W.awa = sub_label(c);
}

static void build_energy(lv_obj_t *t)
{
    lv_obj_t *c;
    c = card(t, 0, 0, 494, 218, "FÖRBRUKARBATTERI");
    W.volt_h = lv_label_create(c); lv_obj_add_style(W.volt_h, &st_mid, 0); lv_obj_align(W.volt_h, LV_ALIGN_TOP_RIGHT, 0, -4);
    W.soc = value_row(c, "%", -52);
    W.bar_h = mk_bar(c, lv_pct(100), 18); lv_obj_align(W.bar_h, LV_ALIGN_BOTTOM_MID, 0, -26);
    W.sub_h = sub_label(c);

    c = card(t, 506, 0, 494, 218, "STARTBATTERI");
    W.volt_s = value_row(c, "V", -52);
    W.bar_s = mk_bar(c, lv_pct(100), 18); lv_obj_align(W.bar_s, LV_ALIGN_BOTTOM_MID, 0, -26);
    lv_label_set_text(sub_label(c), "Motor");

    c = card(t, 0, 230, 241, 218, "SOL");          W.solar = value_row(c, "W", -26); W.solar_sub = sub_label(c);
    c = card(t, 253, 230, 241, 218, "FÖRBRUKNING"); W.load = value_row(c, "W", -26);  lv_label_set_text(sub_label(c), tx("Uppskattad"));
    c = card(t, 506, 230, 241, 218, "LUFTTRYCK");   W.pressure = value_row(c, "hPa", -26); lv_label_set_text(sub_label(c), "Barometer");
    c = card(t, 759, 230, 241, 218, "MOTOR");       W.rpm = value_row(c, "rpm", -26); W.rpm_sub = sub_label(c);
}

static void build_tanks(lv_obj_t *t)
{
    static const char *names[4] = {"FÄRSKVATTEN", "DIESEL", "GRÅVATTEN", "SEPTIK"};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *c = card(t, i * 253, 0, 241, 448, names[i]);
        W.tank_bar[i] = mk_bar(c, 110, 300);
        lv_obj_set_style_radius(W.tank_bar[i], 14, LV_PART_MAIN);
        lv_obj_set_style_radius(W.tank_bar[i], 10, LV_PART_INDICATOR);
        lv_obj_align(W.tank_bar[i], LV_ALIGN_TOP_MID, 0, 30);
        W.tank_val[i] = value_row(c, "%", 0);
        lv_obj_align(lv_obj_get_parent(W.tank_val[i]), LV_ALIGN_BOTTOM_MID, 0, 0);
    }
}

static lv_obj_t *mk_btn(lv_obj_t *par, const char *txt, bool primary, lv_event_cb_t cb, lv_event_code_t code)
{
    lv_obj_t *b = lv_button_create(par);
    lv_obj_add_style(b, primary ? &st_btn_primary : &st_btn, 0);
    lv_obj_set_size(b, lv_pct(100), 58);
    lv_obj_add_event_cb(b, cb, code, NULL);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, tx(txt));
    lv_obj_center(l);
    return l;
}

static void build_trip(lv_obj_t *t)
{
    lv_obj_t *c;
    c = card(t, 0, 0, 325, 200, "DISTANS (RESA)");    W.trip_dist = value_row(c, "nm", 0);
    c = card(t, 337, 0, 325, 200, "TID UNDER GÅNG");  W.trip_time = value_row(c, NULL, 0);
    c = card(t, 674, 0, 325, 200, "SNITTFART");       W.trip_avg  = value_row(c, "kn", 0);

    c = card(t, 0, 212, 662, 236, "LOGGBOK");
    lv_obj_t *cont = lv_obj_create(c);
    lv_obj_remove_style_all(cont);
    lv_obj_set_size(cont, lv_pct(100), 236 - 28 - 30);
    lv_obj_align(cont, LV_ALIGN_TOP_LEFT, 0, 28);
    lv_obj_set_scroll_dir(cont, LV_DIR_VER);
    W.log_lbl = lv_label_create(cont);
    lv_obj_set_width(W.log_lbl, lv_pct(100));
    lv_obj_add_style(W.log_lbl, &st_sub, 0);
    lv_obj_set_style_text_line_space(W.log_lbl, 6, 0);

    c = card(t, 674, 212, 325, 236, NULL);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(c, 10, 0);
    mk_btn(c, "+ Loggpost nu", true, on_log, LV_EVENT_CLICKED);
    mk_btn(c, "Nollställ resa (håll in)", false, on_trip_reset, LV_EVENT_LONG_PRESSED);
    W.depth_btn_lbl = mk_btn(c, "", false, on_depth_alarm, LV_EVENT_CLICKED);
    char b[40]; snprintf(b, sizeof b, "Djuplarm: %.1f m", S.depth_alarm_dm / 10.0f);
    lbl_set(W.depth_btn_lbl, b);
}

void ui_init(void)
{
    persist_load();

    lv_display_t *disp = lv_display_get_default();
    lv_theme_t *th = lv_theme_default_init(disp, lv_color_hex(DAY.accent), lv_color_hex(DAY.ok), true, F_SMALL);
    lv_display_set_theme(disp, th);
    styles_init();

    lv_obj_t *scr = lv_screen_active();
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    build_topbar(scr);

    lv_obj_t *tv = lv_tabview_create(scr);
    lv_obj_set_pos(tv, 0, 56);
    lv_obj_set_size(tv, 1024, 600 - 56);
    lv_tabview_set_tab_bar_position(tv, LV_DIR_BOTTOM);
    lv_tabview_set_tab_bar_size(tv, 72);
    lv_obj_set_style_bg_opa(tv, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(lv_tabview_get_content(tv), LV_OPA_TRANSP, 0);

    build_nav(add_tab(tv, "Navigering"));
    build_energy(add_tab(tv, "Energi"));
    build_tanks(add_tab(tv, "Tankar"));
    build_trip(add_tab(tv, "Resa & logg"));

    lv_obj_t *bar = lv_tabview_get_tab_bar(tv);
    lv_obj_add_style(bar, &st_tabbar, 0);
    for (uint32_t i = 0; i < lv_obj_get_child_count(bar); i++) {
        lv_obj_t *btn = lv_obj_get_child(bar, i);
        lv_obj_add_style(btn, &st_tabbtn, 0);
        lv_obj_add_style(btn, &st_tabbtn_on, LV_STATE_CHECKED);
    }

    apply_palette();
    render_log();
    tick_cb(NULL);
    refresh_cb(NULL);
    lv_timer_create(refresh_cb, 500, NULL);
    lv_timer_create(tick_cb, 1000, NULL);
}
