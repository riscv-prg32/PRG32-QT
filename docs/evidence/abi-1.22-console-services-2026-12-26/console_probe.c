/* ABI 1.20-1.22 probe: key modifiers, no-card answers, web, Store install and stored icon. */
#include "prg32.h"
static int stage;
static uint8_t data[64];
static char url[PRG32_WEB_URL_MAX];
void probe_init(void) {
    prg32_debug("P22 sd avail=%d eof=%d list=%d run=%d", prg32_sd_available(), prg32_sd_eof(0),
                prg32_cart_card_list(0, url, sizeof url), prg32_cart_card_run("x.prg32"));
    prg32_debug("P22 bad url=%d card=%d idle=%d", prg32_web_get("ftp://x/"),
                prg32_store_install("it.uniparthenope.pong", "1.0.0", PRG32_STORE_TO_CARD), prg32_web_status());
    prg32_debug("P22 get=%d", prg32_web_get("store:/api/games?limit=2"));
}
void probe_update(void) {
    uint16_t key = prg32_read_key();
    if (key) prg32_debug("P22 key=0x%x", key);
    if (stage > 1) return;
    int status = prg32_web_status();
    if (status == 0) return;
    if (stage == 0) {
        int n = prg32_web_read(0, data, sizeof data - 1);
        int u = prg32_web_url(url, sizeof url);
        data[n > 0 ? n : 0] = 0;
        prg32_debug("P22 web status=%d size=%d read=%d url=%d %s", status, prg32_web_size(), n, u, url);
        prg32_debug("P22 body %.40s", (char *)data);
        prg32_debug("P22 install=%d", prg32_store_install("it.uniparthenope.pong", "1.0.0", 7));
        stage = 1;
    } else {
        int n = prg32_cart_icon_read(7, 0, data, 8);
        prg32_debug("P22 installed status=%d icon=%d %x%c%c%c", status, n, data[0], data[1], data[2], data[3]);
        prg32_web_close();
        prg32_debug("P22 again=%d idle=%d", prg32_store_install("it.uniparthenope.pong", "1.0.0", 7), prg32_web_status());
        stage = 2;
    }
}
void probe_draw(void) { prg32_gfx_clear(stage == 2 ? PRG32_COLOR_GREEN : PRG32_COLOR_BLUE); }
