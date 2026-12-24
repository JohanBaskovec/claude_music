/*
 * studio_ui.c — Interface complète du DAW collaboratif écrite en 100 % C pur,
 * compilée en WebAssembly (clang --target=wasm32 --no-standard-libraries)
 * avec le moteur DSP identique (studio_dsp.h) et JSON (studio_json.h).
 *
 * Rendu logiciel direct dans un framebuffer RGBA32 (uint32_t) blité sur <canvas>.
 * Pensé d'abord pour le tactile sur Android (portrait, écran partagé et desktop).
 */

#include "studio_dsp.h"
#include "studio_json.h"

#ifdef __wasm__
#define WASM_EXPORT __attribute__((visibility("default")))
#else
#define WASM_EXPORT
#endif

#define FB_MAX_W 1280
#define FB_MAX_H  960
#define IO_CAP 131072
#define AUD_MAX  2048

/* Buffers statiques dans la mémoire linéaire WASM (zéro malloc !) */
static uint32_t g_fb[FB_MAX_W * FB_MAX_H];
static char     g_io[IO_CAP];
static float    g_aud[AUD_MAX * 2]; /* [0..n-1] = L, [n..2n-1] = R */

static StudioSong   g_song;
static StudioEngine g_eng;

/* État UI pur C */
static int g_w = 420, g_h = 740;
static int g_tab = TRK_DRUMS;       /* 0..5 = pistes, 6 = MIX */
static int g_edit_bar = 0;          /* mesure actuellement affichée (0..bars-1) */
static int g_bar_page = 0;          /* page de 8 mesures quand bars > 8 */
static int g_oct_base[ST_MEL_TRACKS] = { 60, 48, 48, 60, 33 }; /* MIDI bas du piano roll */
static int g_note_len = 2;          /* durée par défaut des nouvelles notes */
static int g_dirty = 0;             /* 1 si l'utilisateur a modifié g_song */
static int g_play_dirty = 0;        /* 1 si play/stop a été basculé par l'UI */
static int g_sync_flash = 0;        /* compteur frames pour le flash SYNC vert */
static int g_drag_kind = 0;         /* 0=none, 1=mix vol slider, 2=knob slider */
static int g_drag_idx = 0;

/* Couleurs RGBA32 little-endian (0xAABBGGRR pour ImageData Canvas) */
static inline uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    return ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
}

static inline uint32_t rgb(uint8_t r, uint8_t g, uint8_t b) { return rgba(r, g, b, 255); }

static uint32_t c_bg, c_panel, c_panel2, c_border, c_text, c_dim, c_playhead, c_mint, c_gold, c_coral;
static uint32_t c_trk[7];

static void init_palette(void)
{
    c_bg       = rgb(11, 14, 20);
    c_panel    = rgb(20, 25, 36);
    c_panel2   = rgb(28, 35, 50);
    c_border   = rgb(44, 54, 74);
    c_text     = rgb(232, 238, 248);
    c_dim      = rgb(125, 138, 162);
    c_playhead = rgb(56, 189, 248);
    c_mint     = rgb(34, 197, 94);
    c_gold     = rgb(245, 183, 59);
    c_coral    = rgb(244, 63, 94);

    c_trk[0] = rgb(255, 107, 74);  /* DRUMS   */
    c_trk[1] = rgb(245, 183, 59);  /* PIANO   */
    c_trk[2] = rgb(52, 211, 153);  /* STRINGS */
    c_trk[3] = rgb(167, 139, 250); /* POLY    */
    c_trk[4] = rgb(56, 189, 248);  /* LEAD    */
    c_trk[5] = rgb(244, 63, 94);   /* BASS    */
    c_trk[6] = rgb(226, 232, 240); /* MIX     */
}

static inline uint32_t blend(uint32_t bg, uint32_t fg, int alpha)
{
    int ia = 255 - alpha;
    int r = (((bg & 0xFF) * ia) + ((fg & 0xFF) * alpha)) >> 8;
    int g = ((((bg >> 8) & 0xFF) * ia) + (((fg >> 8) & 0xFF) * alpha)) >> 8;
    int b = ((((bg >> 16) & 0xFF) * ia) + (((fg >> 16) & 0xFF) * alpha)) >> 8;
    return rgb((uint8_t)r, (uint8_t)g, (uint8_t)b);
}

static void fill_rect(int x, int y, int w, int h, uint32_t col)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > g_w) w = g_w - x;
    if (y + h > g_h) h = g_h - y;
    if (w <= 0 || h <= 0) return;
    for (int j = y; j < y + h; j++) {
        uint32_t *row = &g_fb[j * g_w + x];
        for (int i = 0; i < w; i++) row[i] = col;
    }
}

static void stroke_rect(int x, int y, int w, int h, uint32_t col)
{
    fill_rect(x, y, w, 1, col);
    fill_rect(x, y + h - 1, w, 1, col);
    fill_rect(x, y, 1, h, col);
    fill_rect(x + w - 1, y, 1, h, col);
}

static void fill_round(int x, int y, int w, int h, uint32_t col)
{
    if (w < 4 || h < 4) { fill_rect(x, y, w, h, col); return; }
    fill_rect(x + 1, y, w - 2, h, col);
    fill_rect(x, y + 1, 1, h - 2, col);
    fill_rect(x + w - 1, y + 1, 1, h - 2, col);
}

/* ==================== POLICE BITMAP 5x7 EN C PUR ==================== */

static const uint8_t *glyph5x7(char ch)
{
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    static const uint8_t sp[7] = {0,0,0,0,0,0,0};
    static const uint8_t dig[10][7] = {
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 0 */
        {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 1 */
        {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, /* 2 */
        {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E}, /* 3 */
        {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* 4 */
        {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* 5 */
        {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, /* 6 */
        {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* 7 */
        {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* 8 */
        {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, /* 9 */
    };
    static const uint8_t alpha[26][7] = {
        {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, /* A */
        {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, /* B */
        {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* C */
        {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, /* D */
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* E */
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, /* F */
        {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, /* G */
        {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, /* H */
        {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, /* I */
        {0x07,0x02,0x02,0x02,0x12,0x12,0x0C}, /* J */
        {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, /* K */
        {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, /* L */
        {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* M */
        {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, /* N */
        {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* O */
        {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* P */
        {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, /* Q */
        {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, /* R */
        {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, /* S */
        {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, /* T */
        {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, /* U */
        {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, /* V */
        {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, /* W */
        {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* X */
        {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, /* Y */
        {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, /* Z */
    };
    static const uint8_t sym_plus[7]  = {0x00,0x04,0x04,0x1F,0x04,0x04,0x00};
    static const uint8_t sym_minus[7] = {0x00,0x00,0x00,0x1F,0x00,0x00,0x00};
    static const uint8_t sym_slash[7] = {0x01,0x02,0x02,0x04,0x08,0x08,0x10};
    static const uint8_t sym_sharp[7] = {0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A};
    static const uint8_t sym_star[7]  = {0x04,0x15,0x0E,0x1F,0x0E,0x15,0x04};
    static const uint8_t sym_excl[7]  = {0x04,0x04,0x04,0x04,0x04,0x00,0x04};
    static const uint8_t sym_colon[7] = {0x00,0x04,0x04,0x00,0x04,0x04,0x00};
    static const uint8_t sym_dot[7]   = {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C};
    static const uint8_t sym_play[7]  = {0x10,0x18,0x1C,0x1E,0x1C,0x18,0x10};
    static const uint8_t sym_stop[7]  = {0x00,0x1F,0x1F,0x1F,0x1F,0x1F,0x00};
    static const uint8_t sym_up[7]    = {0x04,0x0E,0x1F,0x04,0x04,0x04,0x00};
    static const uint8_t sym_dn[7]    = {0x00,0x04,0x04,0x04,0x1F,0x0E,0x04};

    if (ch >= '0' && ch <= '9') return dig[ch - '0'];
    if (ch >= 'A' && ch <= 'Z') return alpha[ch - 'A'];
    if (ch == '+') return sym_plus;
    if (ch == '-') return sym_minus;
    if (ch == '/') return sym_slash;
    if (ch == '#') return sym_sharp;
    if (ch == '*') return sym_star;
    if (ch == '!') return sym_excl;
    if (ch == ':') return sym_colon;
    if (ch == '.') return sym_dot;
    if (ch == '>') return sym_play;
    if (ch == '=') return sym_stop;
    if (ch == '^') return sym_up;
    if (ch == 'v' || ch == 'V') return sym_dn;
    return sp;
}

static void draw_text(int x, int y, const char *s, int sc, uint32_t col)
{
    int cx = x;
    while (s && *s) {
        const uint8_t *g = glyph5x7(*s++);
        for (int r = 0; r < 7; r++) {
            uint8_t row = g[r];
            for (int c = 0; c < 5; c++) {
                if (row & (0x10 >> c)) fill_rect(cx + c * sc, y + r * sc, sc, sc, col);
            }
        }
        cx += 6 * sc;
    }
}

static void draw_text_center(int x, int y, int w, int h, const char *s, int sc, uint32_t col)
{
    int len = (int)st_strlen(s);
    int tw = len * 6 * sc - sc;
    int th = 7 * sc;
    draw_text(x + (w - tw) / 2, y + (h - th) / 2, s, sc, col);
}

static void int_to_str(int v, char *out)
{
    char tmp[12]; int n = 0, p = 0;
    if (v < 0) { out[p++] = '-'; v = -v; }
    if (v == 0) { out[p++] = '0'; out[p] = '\0'; return; }
    while (v > 0 && n < 11) { tmp[n++] = (char)('0' + (v % 10)); v /= 10; }
    while (n > 0) out[p++] = tmp[--n];
    out[p] = '\0';
}

static void midi_name(int midi, char *out)
{
    static const char *nm[12] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
    const char *s = nm[midi % 12];
    int p = 0;
    while (*s) out[p++] = *s++;
    int oct = (midi / 12) - 1;
    out[p++] = (char)('0' + st_clampi(oct, 0, 9));
    out[p] = '\0';
}

static int in_scale(int midi, int root, int minor)
{
    static const uint8_t sc_min[12] = { 1,0,1,1,0,1,0,1,1,0,1,0 };
    static const uint8_t sc_maj[12] = { 1,0,1,0,1,1,0,1,0,1,0,1 };
    int deg = ((midi - root) % 12 + 12) % 12;
    return minor ? sc_min[deg] : sc_maj[deg];
}

/* ==================== GÉOMÉTRIE RESPONSIVE (ANDROID + DESKTOP) ==================== */

typedef struct {
    int pad;
    int y_top, h_top;
    int y_tabs, h_tabs;
    int y_bars, h_bars;
    int y_work, h_work;
    int sc; /* échelle police (1 ou 2) */
} UiLayout;

static UiLayout get_layout(void)
{
    UiLayout L;
    L.sc    = (g_w >= 680) ? 2 : 1;
    L.pad   = (g_w >= 680) ? 10 : 6;
    L.h_top = (g_w >= 680) ? 54 : 44;
    L.h_tabs = (g_w >= 680) ? 42 : 34;
    L.h_bars = (g_w >= 680) ? 44 : 36;
    L.y_top  = L.pad;
    L.y_tabs = L.y_top + L.h_top + L.pad;
    L.y_bars = L.y_tabs + L.h_tabs + L.pad;
    L.y_work = L.y_bars + L.h_bars + L.pad;
    L.h_work = g_h - L.y_work - L.pad;
    if (L.h_work < 120) L.h_work = 120;
    return L;
}

static int hit(int px, int py, int x, int y, int w, int h)
{
    return px >= x && px < x + w && py >= y && py < y + h;
}

static const char *meter_label(int spb)
{
    if (spb == 6)  return "3/8";
    if (spb == 8)  return "2/4";
    if (spb == 10) return "5/8";
    if (spb == 12) return "3/4";
    if (spb == 14) return "7/8";
    if (spb == 16) return "4/4";
    if (spb == 18) return "9/8";
    if (spb == 20) return "5/4";
    if (spb == 22) return "11/8";
    if (spb == 24) return "6/4";
    return "7/8";
}

/* ==================== RENDU VISUEL DU STUDIO EN C PUR ==================== */

static void render_ui(void)
{
    UiLayout L = get_layout();
    fill_rect(0, 0, g_w, g_h, c_bg);

    int ed_spb = st_bar_steps(&g_song, g_edit_bar);
    float ed_bpm = st_bar_bpm(&g_song, g_edit_bar);
    int custom_bpm = (g_song.bar_bpm[g_edit_bar] > 0.0f);
    int custom_met = (g_song.bar_steps[g_edit_bar] > 0);

    /* ---- 1. BARRE DE TRANSPORT (BPM & métrique de la mesure sélectionnée) ---- */
    int tx = L.pad, ty = L.y_top, th = L.h_top;
    int tw = g_w - 2 * L.pad;
    fill_round(tx, ty, tw, th, c_panel);
    stroke_rect(tx, ty, tw, th, c_border);

    int play_w = (g_w >= 540) ? 92 : 64;
    uint32_t pcol = g_eng.playing ? c_mint : rgb(245, 158, 11);
    fill_round(tx + 5, ty + 5, play_w, th - 10, blend(c_panel2, pcol, 195));
    draw_text_center(tx + 5, ty + 5, play_w, th - 10, g_eng.playing ? "= STOP" : "> PLAY", L.sc, rgb(10, 12, 16));

    /* BPM [-] 168 [+] de la mesure courante */
    int bx = tx + play_w + 10;
    int bw_btn = (g_w >= 540) ? 34 : 26;
    int bw_lbl = (g_w >= 540) ? 84 : 52;
    fill_round(bx, ty + 6, bw_btn, th - 12, c_panel2);
    draw_text_center(bx, ty + 6, bw_btn, th - 12, "-", L.sc, c_text);
    char bstr[16]; int_to_str((int)(ed_bpm + 0.5f), bstr);
    draw_text_center(bx + bw_btn, ty + 6, bw_lbl, th - 12, bstr, L.sc, custom_bpm ? c_playhead : c_gold);
    fill_round(bx + bw_btn + bw_lbl, ty + 6, bw_btn, th - 12, c_panel2);
    draw_text_center(bx + bw_btn + bw_lbl, ty + 6, bw_btn, th - 12, "+", L.sc, c_text);

    /* Métrique [7/8] de la mesure courante */
    int mx = bx + bw_btn * 2 + bw_lbl + 8;
    int mw = (g_w >= 540) ? 68 : 44;
    fill_round(mx, ty + 6, mw, th - 12, c_panel2);
    stroke_rect(mx, ty + 6, mw, th - 12, custom_met ? c_playhead : c_border);
    draw_text_center(mx, ty + 6, mw, th - 12, meter_label(ed_spb), L.sc, c_playhead);

    /* VU mètre stéréo + indicateur SYNC */
    int vx = mx + mw + 10;
    int vw = (tx + tw - 8) - vx;
    if (vw > 36) {
        int sw = (g_w >= 540) ? 58 : 34;
        int vbw = vw - sw - 6;
        if (vbw > 12) {
            int vh = (th - 18) / 2;
            fill_rect(vx, ty + 7, vbw, vh, rgb(15, 20, 28));
            fill_rect(vx, ty + 10 + vh, vbw, vh, rgb(15, 20, 28));
            int wl = (int)(st_clampf(g_eng.vu_l * 1.15f, 0.0f, 1.0f) * (float)vbw);
            int wr = (int)(st_clampf(g_eng.vu_r * 1.15f, 0.0f, 1.0f) * (float)vbw);
            fill_rect(vx, ty + 7, wl, vh, wl > vbw * 8 / 10 ? c_coral : c_mint);
            fill_rect(vx, ty + 10 + vh, wr, vh, wr > vbw * 8 / 10 ? c_coral : c_playhead);
        }
        int sx = tx + tw - sw - 6;
        uint32_t scol = (g_sync_flash > 0) ? c_mint : c_panel2;
        fill_round(sx, ty + 8, sw, th - 16, scol);
        draw_text_center(sx, ty + 8, sw, th - 16, "LIVE", 1, g_sync_flash > 0 ? rgb(8, 12, 16) : c_mint);
    }
    if (g_sync_flash > 0) g_sync_flash--;

    /* ---- 2. ONGLETS DES PISTES ---- */
    static const char *tnames[7] = { "DRM", "PNO", "STR", "PLY", "LED", "BAS", "MIX" };
    int tab_w = (tw - 6 * 4) / 7;
    for (int t = 0; t < 7; t++) {
        int x = L.pad + t * (tab_w + 4);
        int active = (g_tab == t);
        uint32_t bg = active ? blend(c_panel2, c_trk[t], 175) : c_panel;
        fill_round(x, L.y_tabs, tab_w, L.h_tabs, bg);
        if (active) stroke_rect(x, L.y_tabs, tab_w, L.h_tabs, c_trk[t]);
        else stroke_rect(x, L.y_tabs, tab_w, L.h_tabs, c_border);

        uint32_t fg = active ? rgb(10, 12, 16) : ((t < 6 && g_song.mute[t]) ? c_dim : c_text);
        draw_text_center(x, L.y_tabs, tab_w, L.h_tabs, tnames[t], L.sc, fg);
        if (t < 6) {
            uint32_t dot = g_song.solo[t] ? c_gold : (g_song.mute[t] ? rgb(65, 72, 88) : c_trk[t]);
            fill_rect(x + 4, L.y_tabs + L.h_tabs - 4, tab_w - 8, 2, dot);
        }
    }

    /* ---- 3. BANDEAU MESURES (paginé par 8 jusqu'à 32 mesures) + MARQUEURS + BOUCLE ---- */
    int nbars = st_clampi(g_song.bars, 1, ST_MAX_BARS);
    int max_page = (nbars - 1) / 8;
    if (g_bar_page > max_page) g_bar_page = max_page;
    int p_start = g_bar_page * 8;
    int p_cnt = nbars - p_start;
    if (p_cnt > 8) p_cnt = 8;

    int act_w = (g_w >= 540) ? 148 : 102;
    int nav_w = (nbars > 8) ? ((g_w >= 540) ? 26 : 20) : 0;
    int bx0 = L.pad + (nav_w ? nav_w + 3 : 0);
    int bars_area = tw - act_w - 6 - (nav_w ? (nav_w + 3) * 2 : 0);
    int bar_w = (bars_area - (p_cnt - 1) * 3) / p_cnt;
    if (bar_w < 16) bar_w = 16;

    if (nav_w) {
        fill_round(L.pad, L.y_bars, nav_w, L.h_bars, g_bar_page > 0 ? c_panel2 : c_panel);
        draw_text_center(L.pad, L.y_bars, nav_w, L.h_bars, "-", 1, g_bar_page > 0 ? c_text : c_dim);
        int nx = bx0 + p_cnt * (bar_w + 3);
        fill_round(nx, L.y_bars, nav_w, L.h_bars, g_bar_page < max_page ? c_panel2 : c_panel);
        draw_text_center(nx, L.y_bars, nav_w, L.h_bars, "+", 1, g_bar_page < max_page ? c_text : c_dim);
    }

    for (int k = 0; k < p_cnt; k++) {
        int b = p_start + k;
        int x = bx0 + k * (bar_w + 3);
        int in_loop = (b >= g_song.loop_start && b < g_song.loop_end);
        int is_ed   = (b == g_edit_bar);
        int is_pl   = (g_eng.playing && b == g_eng.cur_bar);
        uint32_t bg = is_ed ? blend(c_panel2, c_trk[g_tab], 150) : (in_loop ? c_panel2 : c_panel);
        fill_round(x, L.y_bars, bar_w, L.h_bars, bg);
        if (is_pl) stroke_rect(x, L.y_bars, bar_w, L.h_bars, c_playhead);
        else stroke_rect(x, L.y_bars, bar_w, L.h_bars, in_loop ? c_border : rgb(24, 30, 42));

        char num[6]; int_to_str(b + 1, num);
        draw_text_center(x, L.y_bars, bar_w, L.h_bars - 6, num, L.sc, is_ed ? rgb(10, 12, 16) : (in_loop ? c_text : c_dim));
        /* Petit point cyan en haut à droite si la mesure a sa propre métrique ou son propre BPM */
        if (g_song.bar_steps[b] != 0 || g_song.bar_bpm[b] != 0.0f)
            fill_rect(x + bar_w - 5, L.y_bars + 3, 3, 3, is_ed ? rgb(10, 12, 16) : c_playhead);
        if (g_song.bar_mark[b] == MARK_LIKE)
            fill_rect(x + 3, L.y_bars + L.h_bars - 5, bar_w - 6, 3, c_gold);
        else if (g_song.bar_mark[b] == MARK_CHANGE)
            fill_rect(x + 3, L.y_bars + L.h_bars - 5, bar_w - 6, 3, c_coral);
    }

    /* Boutons [MARK] et [LOOP] */
    int ax = L.pad + tw - act_w;
    int mw2 = (act_w - 4) / 2;
    uint8_t mk = g_song.bar_mark[g_edit_bar];
    uint32_t mbg = (mk == MARK_LIKE) ? blend(c_panel2, c_gold, 180) :
                   (mk == MARK_CHANGE ? blend(c_panel2, c_coral, 180) : c_panel2);
    fill_round(ax, L.y_bars, mw2, L.h_bars, mbg);
    draw_text_center(ax, L.y_bars, mw2, L.h_bars,
                     mk == MARK_LIKE ? "* OK" : (mk == MARK_CHANGE ? "! FIX" : "MARK"),
                     1, mk ? rgb(10, 12, 16) : c_dim);

    int lp_all = (g_song.loop_start == 0 && g_song.loop_end == g_song.bars);
    fill_round(ax + mw2 + 4, L.y_bars, act_w - mw2 - 4, L.h_bars,
               lp_all ? c_panel2 : blend(c_panel2, c_playhead, 150));
    char ltxt[16];
    if (lp_all) {
        st_copy_str(ltxt, "ALL", sizeof(ltxt));
    } else {
        char s1[6], s2[6];
        int_to_str(g_song.loop_start + 1, s1);
        int p = 0;
        for (int i = 0; s1[i]; i++) ltxt[p++] = s1[i];
        if (g_song.loop_end > g_song.loop_start + 1) {
            ltxt[p++] = '-';
            int_to_str(g_song.loop_end, s2);
            for (int i = 0; s2[i]; i++) ltxt[p++] = s2[i];
        }
        ltxt[p] = '\0';
    }
    draw_text_center(ax + mw2 + 4, L.y_bars, act_w - mw2 - 4, L.h_bars, ltxt, 1, lp_all ? c_text : rgb(10, 12, 16));

    /* ---- 4. ZONE PRINCIPALE (DRUMS / PIANO ROLL / MIX) ---- */
    int wx = L.pad, wy = L.y_work, ww = tw, wh = L.h_work;
    fill_round(wx, wy, ww, wh, c_panel);
    stroke_rect(wx, wy, ww, wh, c_border);

    int spb = ed_spb;

    if (g_tab == TRK_DRUMS) {
        static const char *lnames[ST_DRUM_LANES] = { "KCK", "SNR", "GHT", "CH", "OH", "RID", "TOM", "RLL" };
        static const uint32_t lcols[ST_DRUM_LANES] = {
            0xFF4A6BFF, 0xFF3BB7F5, 0xFF8899BB, 0xFFF8BD38, 0xFF99D334, 0xFFFA8BA7, 0xFF5E3FF4, 0xFF22C55E
        };
        int lbl_w = (g_w >= 540) ? 54 : 36;
        int gx = wx + lbl_w + 4;
        int gw = ww - lbl_w - 10;
        int gy = wy + 8;
        int gh = wh - 16;
        int rh = gh / ST_DRUM_LANES;
        int cw = gw / spb;
        if (cw < 8) cw = 8;

        for (int ln = 0; ln < ST_DRUM_LANES; ln++) {
            int y = gy + ln * rh;
            draw_text_center(wx + 2, y, lbl_w, rh, lnames[ln], L.sc, lcols[ln]);
            for (int st = 0; st < spb; st++) {
                int x = gx + st * cw;
                int is_pl = (g_eng.playing && g_eng.cur_bar == g_edit_bar && g_eng.cur_step == st);
                int grp = (spb == 14) ? (st == 0 || st == 4 || st == 8) :
                          (spb == 22) ? (st == 0 || st == 6 || st == 12 || st == 18) : (st % 4 == 0);
                uint32_t cell_bg = grp ? rgb(30, 38, 54) : rgb(21, 27, 39);
                if (is_pl) cell_bg = blend(cell_bg, c_playhead, 85);
                fill_round(x + 1, y + 2, cw - 2, rh - 4, cell_bg);

                uint8_t v = g_song.drums[g_edit_bar][st][ln];
                if (v > 0) {
                    int alpha = (v == 1) ? 115 : (v == 2 ? 195 : 255);
                    uint32_t col = blend(cell_bg, lcols[ln], alpha);
                    int pad_v = (v == 1) ? (rh / 4) : (v == 2 ? (rh / 7) : 3);
                    fill_round(x + 2, y + pad_v, cw - 4, rh - 2 * pad_v, col);
                    if (v == 3) stroke_rect(x + 2, y + pad_v, cw - 4, rh - 2 * pad_v, c_text);
                }
            }
        }
    } else if (g_tab >= 1 && g_tab <= 5) {
        /* Sous-barre Piano Roll : OCT -/+ | LEN 1,2,3,4,6 | M | S | CLR */
        int m = g_tab - 1;
        int sh = (g_w >= 540) ? 36 : 30;
        int sx = wx + 6, sy = wy + 6;
        fill_round(sx, sy, 28, sh - 4, c_panel2);
        draw_text_center(sx, sy, 28, sh - 4, "V", 1, c_text);
        char oname[8]; midi_name(g_oct_base[m], oname);
        draw_text_center(sx + 30, sy, 36, sh - 4, oname, 1, c_trk[g_tab]);
        fill_round(sx + 68, sy, 28, sh - 4, c_panel2);
        draw_text_center(sx + 68, sy, 28, sh - 4, "^", 1, c_text);

        static const int lens[5] = { 1, 2, 3, 4, 6 };
        int lx = sx + 104;
        for (int k = 0; k < 5; k++) {
            int act = (g_note_len == lens[k]);
            fill_round(lx + k * 24, sy, 21, sh - 4, act ? c_trk[g_tab] : c_panel2);
            char ls[4]; int_to_str(lens[k], ls);
            draw_text_center(lx + k * 24, sy, 21, sh - 4, ls, 1, act ? rgb(10, 12, 16) : c_dim);
        }

        int rx = wx + ww - 94;
        fill_round(rx, sy, 26, sh - 4, g_song.mute[g_tab] ? c_coral : c_panel2);
        draw_text_center(rx, sy, 26, sh - 4, "M", 1, g_song.mute[g_tab] ? rgb(10, 12, 16) : c_dim);
        fill_round(rx + 29, sy, 26, sh - 4, g_song.solo[g_tab] ? c_gold : c_panel2);
        draw_text_center(rx + 29, sy, 26, sh - 4, "S", 1, g_song.solo[g_tab] ? rgb(10, 12, 16) : c_dim);
        fill_round(rx + 58, sy, 30, sh - 4, c_panel2);
        draw_text_center(rx + 58, sy, 30, sh - 4, "CLR", 1, c_coral);

        /* Grille Piano Roll (15 demi-tons visibles) */
        int rows = 15;
        int lbl_w = (g_w >= 540) ? 46 : 32;
        int gx = wx + lbl_w + 4;
        int gw = ww - lbl_w - 10;
        int gy = wy + sh + 8;
        int gh = wh - sh - 14;
        int rh = gh / rows;
        if (rh < 10) rh = 10;
        int cw = gw / spb;
        if (cw < 8) cw = 8;

        for (int r = 0; r < rows; r++) {
            int midi = g_oct_base[m] + (rows - 1 - r);
            int y = gy + r * rh;
            int sc_in = in_scale(midi, g_song.key_root, g_song.key_minor);
            int is_root = ((midi % 12) == g_song.key_root);
            char mn[8]; midi_name(midi, mn);
            fill_rect(wx + 2, y + 1, lbl_w - 2, rh - 2, is_root ? rgb(36, 46, 66) : (sc_in ? rgb(22, 28, 42) : rgb(14, 17, 24)));
            draw_text_center(wx + 2, y, lbl_w - 2, rh, mn, 1, is_root ? c_gold : (sc_in ? c_text : c_dim));

            for (int st = 0; st < spb; st++) {
                int x = gx + st * cw;
                int is_pl = (g_eng.playing && g_eng.cur_bar == g_edit_bar && g_eng.cur_step == st);
                uint32_t bg = sc_in ? ((st % 4 == 0) ? rgb(28, 35, 50) : rgb(21, 27, 40)) : rgb(15, 19, 27);
                if (is_pl) bg = blend(bg, c_playhead, 75);
                fill_rect(x + 1, y + 1, cw - 1, rh - 1, bg);
            }
        }

        /* Dessin des notes actives de la mesure */
        for (uint16_t i = 0; i < g_song.note_count[m]; i++) {
            const StudioNote *n = &g_song.notes[m][i];
            if (n->bar != (uint8_t)g_edit_bar) continue;
            int r = (g_oct_base[m] + rows - 1) - (int)n->midi;
            if (r < 0 || r >= rows) continue;
            int x = gx + (int)n->step * cw + 2;
            int span = st_clampi((int)n->len, 1, spb - (int)n->step);
            int nw = span * cw - 3;
            int y = gy + r * rh + 2;
            fill_round(x, y, nw, rh - 3, c_trk[g_tab]);
            stroke_rect(x, y, nw, rh - 3, c_text);
        }
    } else {
        /* Vue MIX + TIMBRE / FX (6 tranches + 8 potentiomètres tactiles) */
        static const char *tfull[6] = { "DRUMS", "PIANO", "STRINGS", "POLY", "LEAD", "BASS" };
        static const char *knames[8] = {
            "SNARE TIGHT", "PIANO FELT", "STR WARMTH", "POLY CUTOFF",
            "LEAD WARMTH", "BASS BITE",  "ROOM MIX",   "REVERB MIX"
        };
        int top_h = (wh * 48) / 100;
        int rh = (top_h - 14) / 6;
        for (int t = 0; t < 6; t++) {
            int y = wy + 8 + t * rh;
            int lbl_w = (g_w >= 540) ? 90 : 58;
            draw_text(wx + 8, y + (rh - 7 * L.sc) / 2, tfull[t], L.sc, c_trk[t]);

            int ms_w = 58;
            int fx = wx + lbl_w + 8;
            int fw = ww - lbl_w - ms_w - 22;
            fill_round(fx, y + 4, fw, rh - 8, rgb(14, 18, 26));
            int fill_w = (int)(st_clampf(g_song.vol[t] / 1.3f, 0.0f, 1.0f) * (float)fw);
            fill_round(fx, y + 4, fill_w, rh - 8, g_song.mute[t] ? rgb(60, 68, 84) : c_trk[t]);
            stroke_rect(fx, y + 4, fw, rh - 8, c_border);

            int mx2 = wx + ww - ms_w - 8;
            fill_round(mx2, y + 4, 26, rh - 8, g_song.mute[t] ? c_coral : c_panel2);
            draw_text_center(mx2, y + 4, 26, rh - 8, "M", 1, g_song.mute[t] ? rgb(10, 12, 16) : c_dim);
            fill_round(mx2 + 30, y + 4, 26, rh - 8, g_song.solo[t] ? c_gold : c_panel2);
            draw_text_center(mx2 + 30, y + 4, 26, rh - 8, "S", 1, g_song.solo[t] ? rgb(10, 12, 16) : c_dim);
        }

        /* 8 sliders de timbre/FX en 2 colonnes x 4 lignes */
        int ky0 = wy + top_h + 6;
        int kh_tot = wh - top_h - 14;
        int krh = kh_tot / 4;
        int col_w = (ww - 24) / 2;
        for (int k = 0; k < 8; k++) {
            int col = k & 1;
            int row = k >> 1;
            int x = wx + 8 + col * (col_w + 8);
            int y = ky0 + row * krh;
            fill_round(x, y + 2, col_w, krh - 6, c_panel2);
            int fill_w = (int)(st_clampf(g_song.knobs[k], 0.0f, 1.0f) * (float)(col_w - 4));
            fill_round(x + 2, y + krh - 14, fill_w, 8, c_playhead);
            draw_text(x + 6, y + 6, knames[k], 1, c_text);
            char pct[8]; int_to_str((int)(g_song.knobs[k] * 100.0f + 0.5f), pct);
            draw_text(x + col_w - 26, y + 6, pct, 1, c_gold);
        }
    }
}

/* ==================== GESTION TACTILE / SOURIS EN C PUR ==================== */

static void handle_mix_drag(int px, int py)
{
    UiLayout L = get_layout();
    int wx = L.pad, ww = g_w - 2 * L.pad;
    (void)py;
    if (g_drag_kind == 1) {
        int lbl_w = (g_w >= 540) ? 90 : 58;
        int fx = wx + lbl_w + 8;
        int fw = ww - lbl_w - 58 - 22;
        if (fw > 10) {
            float v = st_clampf((float)(px - fx) / (float)fw, 0.0f, 1.0f) * 1.3f;
            g_song.vol[g_drag_idx] = v;
            g_dirty = 1;
        }
    } else if (g_drag_kind == 2) {
        int col = g_drag_idx & 1;
        int col_w = (ww - 24) / 2;
        int x = wx + 8 + col * (col_w + 8);
        if (col_w > 10) {
            g_song.knobs[g_drag_idx] = st_clampf((float)(px - x) / (float)col_w, 0.0f, 1.0f);
            g_dirty = 1;
        }
    }
}

static void handle_pointer(int kind, int px, int py)
{
    if (kind == 2) { g_drag_kind = 0; return; }
    if (kind == 1) {
        if (g_drag_kind != 0) handle_mix_drag(px, py);
        return;
    }

    /* kind == 0 : pointerdown */
    UiLayout L = get_layout();
    int tx = L.pad, ty = L.y_top, th = L.h_top;
    int tw = g_w - 2 * L.pad;

    /* 1. Transport */
    if (py >= ty && py < ty + th) {
        int play_w = (g_w >= 540) ? 92 : 64;
        if (hit(px, py, tx + 5, ty + 5, play_w, th - 10)) {
            g_eng.playing = !g_eng.playing;
            if (g_eng.playing) {
                g_eng.cur_bar = g_song.loop_start;
                g_eng.cur_step = 0;
                g_eng.step_phase = 0.0;
            }
            g_play_dirty = 1;
            return;
        }
        int bx = tx + play_w + 10;
        int bw_btn = (g_w >= 540) ? 34 : 26;
        int bw_lbl = (g_w >= 540) ? 84 : 52;
        if (hit(px, py, bx, ty + 4, bw_btn, th - 8)) {
            float nb = st_clampf(st_bar_bpm(&g_song, g_edit_bar) - 2.0f, 50.0f, 240.0f);
            g_song.bar_bpm[g_edit_bar] = nb;
            g_dirty = 1; return;
        }
        if (hit(px, py, bx + bw_btn + bw_lbl, ty + 4, bw_btn, th - 8)) {
            float nb = st_clampf(st_bar_bpm(&g_song, g_edit_bar) + 2.0f, 50.0f, 240.0f);
            g_song.bar_bpm[g_edit_bar] = nb;
            g_dirty = 1; return;
        }
        int mx = bx + bw_btn * 2 + bw_lbl + 8;
        int mw = (g_w >= 540) ? 68 : 44;
        if (hit(px, py, mx, ty + 4, mw, th - 8)) {
            static const uint8_t meters[7] = { 14, 22, 20, 16, 18, 12, 10 };
            int cur_spb = st_bar_steps(&g_song, g_edit_bar);
            int next = 0;
            for (int k = 0; k < 7; k++) if (meters[k] == cur_spb) { next = (k + 1) % 7; break; }
            g_song.bar_steps[g_edit_bar] = meters[next];
            g_dirty = 1; return;
        }
        return;
    }

    /* 2. Onglets pistes */
    if (py >= L.y_tabs && py < L.y_tabs + L.h_tabs) {
        int tab_w = (tw - 6 * 4) / 7;
        for (int t = 0; t < 7; t++) {
            int x = L.pad + t * (tab_w + 4);
            if (hit(px, py, x, L.y_tabs, tab_w, L.h_tabs)) { g_tab = t; return; }
        }
        return;
    }

    /* 3. Mesures (paginées par 8) + Marqueurs + Boucle */
    if (py >= L.y_bars && py < L.y_bars + L.h_bars) {
        int nbars = st_clampi(g_song.bars, 1, ST_MAX_BARS);
        int max_page = (nbars - 1) / 8;
        if (g_bar_page > max_page) g_bar_page = max_page;
        int p_start = g_bar_page * 8;
        int p_cnt = nbars - p_start;
        if (p_cnt > 8) p_cnt = 8;

        int act_w = (g_w >= 540) ? 148 : 102;
        int nav_w = (nbars > 8) ? ((g_w >= 540) ? 26 : 20) : 0;
        int bx0 = L.pad + (nav_w ? nav_w + 3 : 0);
        int bars_area = tw - act_w - 6 - (nav_w ? (nav_w + 3) * 2 : 0);
        int bar_w = (bars_area - (p_cnt - 1) * 3) / p_cnt;
        if (bar_w < 16) bar_w = 16;

        if (nav_w) {
            if (hit(px, py, L.pad, L.y_bars, nav_w, L.h_bars) && g_bar_page > 0) {
                g_bar_page--; g_edit_bar = g_bar_page * 8; return;
            }
            int nx = bx0 + p_cnt * (bar_w + 3);
            if (hit(px, py, nx, L.y_bars, nav_w, L.h_bars) && g_bar_page < max_page) {
                g_bar_page++; g_edit_bar = g_bar_page * 8; return;
            }
        }
        for (int k = 0; k < p_cnt; k++) {
            int x = bx0 + k * (bar_w + 3);
            if (hit(px, py, x, L.y_bars, bar_w, L.h_bars)) { g_edit_bar = p_start + k; return; }
        }
        int ax = L.pad + tw - act_w;
        int mw2 = (act_w - 4) / 2;
        if (hit(px, py, ax, L.y_bars, mw2, L.h_bars)) {
            g_song.bar_mark[g_edit_bar] = (uint8_t)((g_song.bar_mark[g_edit_bar] + 1) % 3);
            g_dirty = 1; return;
        }
        if (hit(px, py, ax + mw2 + 4, L.y_bars, act_w - mw2 - 4, L.h_bars)) {
            if (g_song.loop_start == 0 && g_song.loop_end == g_song.bars) {
                g_song.loop_start = (uint8_t)g_edit_bar;
                g_song.loop_end   = (uint8_t)(g_edit_bar + 1);
            } else if (g_song.loop_end - g_song.loop_start == 1 && g_song.bars >= 4) {
                int half = (g_edit_bar / 4) * 4;
                g_song.loop_start = (uint8_t)half;
                g_song.loop_end   = (uint8_t)(half + 4 <= g_song.bars ? half + 4 : g_song.bars);
            } else {
                g_song.loop_start = 0;
                g_song.loop_end   = g_song.bars;
            }
            g_dirty = 1; return;
        }
        return;
    }

    /* 4. Zone principale */
    int wx = L.pad, wy = L.y_work, ww = tw, wh = L.h_work;
    if (!hit(px, py, wx, wy, ww, wh)) return;
    int spb = st_bar_steps(&g_song, g_edit_bar);

    if (g_tab == TRK_DRUMS) {
        int lbl_w = (g_w >= 540) ? 54 : 36;
        int gx = wx + lbl_w + 4, gw = ww - lbl_w - 10;
        int gy = wy + 8, gh = wh - 16;
        int rh = gh / ST_DRUM_LANES;
        int cw = gw / spb; if (cw < 8) cw = 8;
        int ln = (py - gy) / rh;
        int st = (px - gx) / cw;
        if (ln >= 0 && ln < ST_DRUM_LANES && st >= 0 && st < spb) {
            static const uint8_t cyc[4] = { 2, 0, 3, 1 }; /* off -> med -> accent -> soft -> off */
            uint8_t nv = cyc[g_song.drums[g_edit_bar][st][ln] & 3];
            g_song.drums[g_edit_bar][st][ln] = nv;
            g_dirty = 1;
            /* Pré-écoute immédiate */
            if (nv > 0 && !g_eng.playing) {
                float step_sec = (60.0f / g_song.bpm) * 0.25f;
                st_trig_drum(&g_eng, ln == DL_ROLL ? DL_SNARE : ln, nv == 3 ? 1.0f : (nv == 2 ? 0.76f : 0.42f),
                             ln == DL_KICK ? 48.0f : (ln == DL_TOM ? 132.0f : 196.0f), g_song.knobs[KNOB_SNARE_TIGHT], 0.0f);
                (void)step_sec;
            }
        }
    } else if (g_tab >= 1 && g_tab <= 5) {
        int m = g_tab - 1;
        int sh = (g_w >= 540) ? 36 : 30;
        int sx = wx + 6, sy = wy + 6;
        if (py < wy + sh + 6) {
            if (hit(px, py, sx, sy, 28, sh - 4)) { g_oct_base[m] = st_clampi(g_oct_base[m] - 5, 24, 78); return; }
            if (hit(px, py, sx + 68, sy, 28, sh - 4)) { g_oct_base[m] = st_clampi(g_oct_base[m] + 5, 24, 78); return; }
            static const int lens[5] = { 1, 2, 3, 4, 6 };
            int lx = sx + 104;
            for (int k = 0; k < 5; k++) {
                if (hit(px, py, lx + k * 24, sy, 21, sh - 4)) { g_note_len = lens[k]; return; }
            }
            int rx = wx + ww - 94;
            if (hit(px, py, rx, sy, 26, sh - 4)) { g_song.mute[g_tab] = !g_song.mute[g_tab]; g_dirty = 1; return; }
            if (hit(px, py, rx + 29, sy, 26, sh - 4)) { g_song.solo[g_tab] = !g_song.solo[g_tab]; g_dirty = 1; return; }
            if (hit(px, py, rx + 58, sy, 30, sh - 4)) {
                uint16_t w = 0;
                for (uint16_t i = 0; i < g_song.note_count[m]; i++)
                    if (g_song.notes[m][i].bar != (uint8_t)g_edit_bar) g_song.notes[m][w++] = g_song.notes[m][i];
                g_song.note_count[m] = w;
                g_dirty = 1; return;
            }
            return;
        }
        int rows = 15;
        int lbl_w = (g_w >= 540) ? 46 : 32;
        int gx = wx + lbl_w + 4, gw = ww - lbl_w - 10;
        int gy = wy + sh + 8, gh = wh - sh - 14;
        int rh = gh / rows; if (rh < 10) rh = 10;
        int cw = gw / spb; if (cw < 8) cw = 8;
        int r  = (py - gy) / rh;
        int st = (px - gx) / cw;
        if (r >= 0 && r < rows && st >= 0 && st < spb) {
            int midi = g_oct_base[m] + (rows - 1 - r);
            /* Si une note couvre déjà cette cellule, on la supprime ; sinon on l'ajoute ! */
            int deleted = 0;
            for (uint16_t i = 0; i < g_song.note_count[m]; i++) {
                StudioNote *n = &g_song.notes[m][i];
                if (n->bar == (uint8_t)g_edit_bar && n->midi == (uint8_t)midi &&
                    st >= (int)n->step && st < (int)n->step + (int)n->len) {
                    g_song.notes[m][i] = g_song.notes[m][g_song.note_count[m] - 1];
                    g_song.note_count[m]--;
                    deleted = 1;
                    break;
                }
            }
            if (!deleted) {
                st_song_add_note(&g_song, m, g_edit_bar, st, g_note_len, midi, 108);
            }
            g_dirty = 1;
        }
    } else {
        /* MIX & TIMBRE */
        int top_h = (wh * 48) / 100;
        int rh = (top_h - 14) / 6;
        if (py < wy + top_h) {
            int t = (py - (wy + 8)) / rh;
            if (t >= 0 && t < 6) {
                int ms_w = 58;
                int mx2 = wx + ww - ms_w - 8;
                if (px >= mx2 && px < mx2 + 28) { g_song.mute[t] = !g_song.mute[t]; g_dirty = 1; return; }
                if (px >= mx2 + 28) { g_song.solo[t] = !g_song.solo[t]; g_dirty = 1; return; }
                g_drag_kind = 1; g_drag_idx = t;
                handle_mix_drag(px, py);
            }
        } else {
            int ky0 = wy + top_h + 6;
            int kh_tot = wh - top_h - 14;
            int krh = kh_tot / 4;
            int col_w = (ww - 24) / 2;
            int row = (py - ky0) / krh;
            int col = (px >= wx + 8 + col_w + 4) ? 1 : 0;
            int k = row * 2 + col;
            if (k >= 0 && k < 8) {
                g_drag_kind = 2; g_drag_idx = k;
                handle_mix_drag(px, py);
            }
        }
    }
}

/* ==================== EXPORTS WASM ==================== */

WASM_EXPORT char *wasm_io_ptr(void) { return g_io; }
WASM_EXPORT int   wasm_io_cap(void) { return IO_CAP; }

WASM_EXPORT void wasm_init(int w, int h, float sr)
{
    init_palette();
    g_w = st_clampi(w, 240, FB_MAX_W);
    g_h = st_clampi(h, 240, FB_MAX_H);
    st_song_init_default(&g_song);
    st_engine_init(&g_eng, sr);
}

WASM_EXPORT void wasm_resize(int w, int h)
{
    g_w = st_clampi(w, 240, FB_MAX_W);
    g_h = st_clampi(h, 240, FB_MAX_H);
}

WASM_EXPORT void wasm_pointer(int kind, int x, int y)
{
    handle_pointer(kind, x, y);
}

WASM_EXPORT uint32_t *wasm_render_frame(void)
{
    render_ui();
    return g_fb;
}

WASM_EXPORT float *wasm_render_audio(int nframes)
{
    if (nframes > AUD_MAX) nframes = AUD_MAX;
    if (nframes < 1) nframes = 1;
    st_engine_process(&g_eng, &g_song, g_aud, g_aud + nframes, nframes);
    return g_aud;
}

WASM_EXPORT int wasm_load_json(int len)
{
    if (len <= 0 || len >= IO_CAP) return 0;
    g_io[len] = '\0';
    int ok = st_song_from_json(&g_song, g_io, (size_t)len);
    if (ok) {
        if (g_edit_bar >= g_song.bars) g_edit_bar = 0;
        g_sync_flash = 28;
    }
    return ok;
}

WASM_EXPORT int wasm_export_json(void)
{
    return (int)st_song_to_json(&g_song, g_io, IO_CAP);
}

WASM_EXPORT int wasm_take_dirty(void)
{
    int d = g_dirty;
    g_dirty = 0;
    return d;
}

WASM_EXPORT int wasm_take_play_dirty(void)
{
    int d = g_play_dirty;
    g_play_dirty = 0;
    return d;
}

WASM_EXPORT int   wasm_get_playing(void) { return g_eng.playing; }
WASM_EXPORT void  wasm_set_playing(int p)
{
    g_eng.playing = p ? 1 : 0;
    if (g_eng.playing) {
        g_eng.cur_bar = g_song.loop_start;
        g_eng.cur_step = 0;
        g_eng.step_phase = 0.0;
    }
}
WASM_EXPORT int   wasm_get_bar(void)  { return g_eng.cur_bar; }
WASM_EXPORT int   wasm_get_step(void) { return g_eng.cur_step; }
WASM_EXPORT float wasm_get_vu_l(void) { return g_eng.vu_l; }
WASM_EXPORT float wasm_get_vu_r(void) { return g_eng.vu_r; }

WASM_EXPORT void wasm_set_playhead(int playing, int bar, int step, float vul, float vur)
{
    g_eng.playing  = playing;
    g_eng.cur_bar  = bar;
    g_eng.cur_step = step;
    g_eng.vu_l     = vul;
    g_eng.vu_r     = vur;
}
