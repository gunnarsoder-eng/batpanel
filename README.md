# Båtpanel för VIEWE 7" ESP32-P4 (UEP4S070H1024V600C-WBA)

Samma panel som webbversionen, fast som firmware direkt på skärmen (ESP-IDF + LVGL 9).

- **Navigering:** fart (SOG/STW), kurs (COG/kompass), djup med blinkande larm, vindmätare (AWA/AWS/TWS), vatten- och lufttemperatur
- **Energi:** förbrukarbatteri (SOC, spänning, ström, hur länge det räcker), startbatteri, sol, förbrukning, lufttryck, motor
- **Tankar:** färskvatten, diesel, gråvatten, septik
- **Resa & logg:** distans, tid, snittfart, loggbok (sparas i flash), djuplarm, nollställning (håll in knappen)
- **Nattläge** (rött) i toppraden. Klockan ställs via internet (NTP) när WiFi finns.

Data kommer från en **Signal K-server** (t.ex. Raspberry Pi med OpenPlotter, eller Victron Cerbo GX) över WiFi.
Utan inställningar körs **simulerad data** så att du kan testa direkt.

## 1. Förbered

1. Installera **ESP-IDF 5.4 eller 5.5** (VIEWE har testat med 5.5).
2. Hämta VIEWE:s repo: <https://github.com/VIEWESMART/7-1024X600-ESP32-P4-C6-TOUCH-DISPLAY>
3. Kopiera kortpaketet (BSP) till det här projektet:

   ```
   examples/esp-idf/11_7inch_lvgl_demo_v9/components/esp32_p4_s070_wba
   →  boat-panel-esp32p4/components/esp32_p4_s070_wba
   ```

4. **Viktigt för ESP32-P4 revision 3.x** (t.ex. v3.2): i `components/esp32_p4_s070_wba/esp32_p4_s070_wba.c`, ändra
   `.phy_clk_src = MIPI_DSI_PHY_CLK_SRC_DEFAULT,` till `.phy_clk_src = 0,`.
   Annars kraschar skärmstarten med `abort()` i `_mipi_dsi_ll_set_phy_pllref_clock_source`.
   (GitHub Actions-bygget gör detta automatiskt.)

## 2. Ställ in

```
idf.py set-target esp32p4
idf.py menuconfig
```

Under **Boat panel (Batpanel)**: båtens namn, WiFi, Signal K-serverns IP och port (oftast 3000),
batterikapacitet och batteriernas id i Signal K (`electrical.batteries.<id>`).
Lämna WiFi eller Signal K tomt för simulering.

## 3. Bygg och ladda upp

```
idf.py build flash monitor
```

## Webbinstallation (som Marine Displays)

`docs/` är en installationssida: man ansluter skärmen med USB-C, trycker **Installera** i Chrome/Edge och
firmware flashas direkt från webbläsaren (ESP Web Tools). Efteråt ställs WiFi och Signal K in under
**Inställningar** på själva skärmen, så samma firmware-fil fungerar för alla båtar.

**Enklast – låt GitHub bygga och publicera:**
1. Lägg projektet i ett GitHub-repo (gren `main`).
2. *Settings → Pages → Source:* välj **GitHub Actions**.
3. Pusha. Arbetsflödet `.github/workflows/pages.yml` hämtar VIEWE:s BSP, bygger, slår ihop firmware till
   `docs/firmware/batpanel-p4.bin` och publicerar sidan på `https://<användarnamn>.github.io/<repo>/`.

**Eller bygg lokalt** (i ESP-IDF PowerShell):
```
.\tools\build-web-install.ps1
```
och lägg upp `docs/` på valfri webbserver med **HTTPS** (krävs för Web Serial).

**Testa lokalt:** öppna *inte* `docs/index.html` genom att dubbelklicka – då blir felet
"Failed to download manifest". Kör i stället:
```
.\tools\serve.ps1
```
och öppna `http://localhost:8080/` i Chrome eller Edge.

Höj `version` i `docs/manifest.json` när du släpper en ny version.

## Om något strular

| Problem | Åtgärd |
|---|---|
| Skärmen svart eller randig | menuconfig → *Board Support Package* → *Display* → välj **EK79007** i stället för JD9165 |
| `ESP-Hosted ... unknown version` / ingen WiFi | ESP32-C6:ans firmware måste matcha esp_hosted-versionen. VIEWE har C6-firmware i `firmware/slave-c6` i sitt repo. |
| "Ansluter..." hela tiden | Kontrollera IP/port. I Signal K: *Security* → tillåt läsåtkomst utan inloggning (eller lägg till token-stöd). |
| Värden saknas ("-") | Se vilka sökvägar din server skickar i Signal K *Data Browser* och justera `MAP[]` i `main/signalk.c`. |

## Svenska tecken (å, ä, ö, °)

**GitHub Actions-bygget genererar typsnitten automatiskt** (Montserrat SemiBold, OFL-licens) – firmware från
installationssidan har alltså å/ä/ö/°. Vid lokalt bygge gäller följande:

LVGL:s inbyggda typsnitt saknar å/ä/ö/°, så panelen skriver "Farskvatten" osv. tills du lägger in egna typsnitt.
Generera tre filer med [LVGL Font Converter](https://lvgl.io/tools/fontconverter) eller `lv_font_conv`
från t.ex. Montserrat SemiBold (fri licens, Google Fonts):

| Namn (Name) | Storlek | 
|---|---|
| `boat_font_16` | 16 |
| `boat_font_28` | 28 |
| `boat_font_56` | 56 |

Inställningar: Bpp **4**, Range **`0x20-0x7E,0xB0,0xB7,0xC4,0xC5,0xD6,0xE4,0xE5,0xF6`**, format *LVGL* (v9).

```
npx lv_font_conv --font Montserrat-SemiBold.ttf --size 28 --bpp 4 --format lvgl ^
  -r 0x20-0x7E,0xB0,0xB7,0xC4,0xC5,0xD6,0xE4,0xE5,0xF6 --lv-font-name boat_font_28 -o main/fonts/boat_font_28.c
```

Lägg filerna i `main/fonts/`, kör `idf.py fullclean build` – de används då automatiskt.

## Filer

| Fil | Innehåll |
|---|---|
| `main/main.c` | Startar skärm/touch (VIEWE BSP), gränssnitt och datakälla |
| `main/ui.c` | Hela LVGL-gränssnittet, nattläge, loggbok, larm |
| `main/signalk.c` | WiFi, Signal K WebSocket, omräkning av enheter, simulering |
| `main/boat_data.*` | Gemensam data mellan uppgifterna (med mutex) |
