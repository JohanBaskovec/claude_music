#ifndef STUDIO_JSON_H
#define STUDIO_JSON_H

/*
 * studio_json.h — Sérialiseur, parseur JSON et moteur de patchs chirurgicaux
 * 100 % C pur autonome (freestanding wasm32 + natif Linux).
 */

#include "studio_model.h"

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
} StBuf;

static inline void sb_ch(StBuf *b, char c)
{
    if (b->len + 1 < b->cap) b->buf[b->len++] = c;
    if (b->cap > 0) b->buf[b->len] = '\0';
}

static inline void sb_str(StBuf *b, const char *s)
{
    while (s && *s) sb_ch(b, *s++);
}

static inline void sb_jstr(StBuf *b, const char *s)
{
    sb_ch(b, '"');
    while (s && *s) {
        unsigned char c = (unsigned char)*s++;
        if (c == '"' || c == '\\') { sb_ch(b, '\\'); sb_ch(b, (char)c); }
        else if (c == '\n') { sb_ch(b, '\\'); sb_ch(b, 'n'); }
        else if (c == '\r') { sb_ch(b, '\\'); sb_ch(b, 'r'); }
        else if (c == '\t') { sb_ch(b, '\\'); sb_ch(b, 't'); }
        else if (c >= 0x20) sb_ch(b, (char)c);
    }
    sb_ch(b, '"');
}

static inline void sb_int(StBuf *b, int v)
{
    char tmp[16];
    int n = 0;
    if (v < 0) { sb_ch(b, '-'); v = -v; }
    if (v == 0) { sb_ch(b, '0'); return; }
    while (v > 0 && n < 15) { tmp[n++] = (char)('0' + (v % 10)); v /= 10; }
    while (n > 0) sb_ch(b, tmp[--n]);
}

static inline void sb_u32(StBuf *b, uint32_t v)
{
    char tmp[16];
    int n = 0;
    if (v == 0) { sb_ch(b, '0'); return; }
    while (v > 0 && n < 15) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n > 0) sb_ch(b, tmp[--n]);
}

static inline void sb_f2(StBuf *b, float f)
{
    if (f < 0.0f) { sb_ch(b, '-'); f = -f; }
    int scaled = (int)(f * 100.0f + 0.5f);
    sb_int(b, scaled / 100);
    sb_ch(b, '.');
    int frac = scaled % 100;
    sb_ch(b, (char)('0' + frac / 10));
    sb_ch(b, (char)('0' + frac % 10));
}

static inline size_t st_song_to_json(const StudioSong *s, char *out, size_t cap)
{
    StBuf b = { out, 0, cap };
    if (cap > 0) out[0] = '\0';

    sb_str(&b, "{\"rev\":"); sb_u32(&b, s->rev);
    sb_str(&b, ",\"title\":"); sb_jstr(&b, s->title);
    sb_str(&b, ",\"feedback\":"); sb_jstr(&b, s->feedback);
    sb_str(&b, ",\"bpm\":"); sb_f2(&b, s->bpm);
    sb_str(&b, ",\"steps\":"); sb_int(&b, s->steps_per_bar);
    sb_str(&b, ",\"bars\":"); sb_int(&b, s->bars);
    sb_str(&b, ",\"loop\":["); sb_int(&b, s->loop_start); sb_ch(&b, ','); sb_int(&b, s->loop_end); sb_ch(&b, ']');
    sb_str(&b, ",\"key\":["); sb_int(&b, s->key_root); sb_ch(&b, ','); sb_int(&b, s->key_minor); sb_ch(&b, ']');

    sb_str(&b, ",\"vol\":[");
    for (int i = 0; i < ST_NUM_TRACKS; i++) { if (i) sb_ch(&b, ','); sb_f2(&b, s->vol[i]); }
    sb_str(&b, "],\"pan\":[");
    for (int i = 0; i < ST_NUM_TRACKS; i++) { if (i) sb_ch(&b, ','); sb_f2(&b, s->pan[i]); }
    sb_str(&b, "],\"mute\":[");
    for (int i = 0; i < ST_NUM_TRACKS; i++) { if (i) sb_ch(&b, ','); sb_int(&b, s->mute[i]); }
    sb_str(&b, "],\"solo\":[");
    for (int i = 0; i < ST_NUM_TRACKS; i++) { if (i) sb_ch(&b, ','); sb_int(&b, s->solo[i]); }
    sb_str(&b, "],\"knobs\":[");
    for (int i = 0; i < ST_NUM_KNOBS; i++) { if (i) sb_ch(&b, ','); sb_f2(&b, s->knobs[i]); }
    sb_str(&b, "],\"marks\":[");
    for (int i = 0; i < s->bars; i++) { if (i) sb_ch(&b, ','); sb_int(&b, s->bar_mark[i]); }
    sb_str(&b, "],\"bar_steps\":[");
    for (int i = 0; i < s->bars; i++) { if (i) sb_ch(&b, ','); sb_int(&b, s->bar_steps[i]); }
    sb_str(&b, "],\"bar_bpm\":[");
    for (int i = 0; i < s->bars; i++) { if (i) sb_ch(&b, ','); sb_f2(&b, s->bar_bpm[i]); }

    sb_str(&b, "],\"drums\":[");
    int first = 1;
    for (int bar = 0; bar < s->bars; bar++) {
        int spb = st_bar_steps(s, bar);
        for (int st = 0; st < spb; st++) {
            for (int ln = 0; ln < ST_DRUM_LANES; ln++) {
                uint8_t v = s->drums[bar][st][ln];
                if (!v) continue;
                if (!first) sb_ch(&b, ',');
                first = 0;
                sb_ch(&b, '['); sb_int(&b, bar); sb_ch(&b, ','); sb_int(&b, st);
                sb_ch(&b, ','); sb_int(&b, ln);  sb_ch(&b, ','); sb_int(&b, v); sb_ch(&b, ']');
            }
        }
    }

    sb_str(&b, "],\"notes\":[");
    for (int m = 0; m < ST_MEL_TRACKS; m++) {
        if (m) sb_ch(&b, ',');
        sb_ch(&b, '[');
        for (uint16_t i = 0; i < s->note_count[m]; i++) {
            const StudioNote *n = &s->notes[m][i];
            if (i) sb_ch(&b, ',');
            sb_ch(&b, '[');
            sb_int(&b, n->bar); sb_ch(&b, ','); sb_int(&b, n->step); sb_ch(&b, ',');
            sb_int(&b, n->len); sb_ch(&b, ','); sb_int(&b, n->midi); sb_ch(&b, ',');
            sb_int(&b, n->vel); sb_ch(&b, ']');
        }
        sb_ch(&b, ']');
    }
    sb_str(&b, "]}");
    return b.len;
}

/* ==================== PARSEUR JSON MINIMALISTE AUTONOME ==================== */

typedef struct {
    const char *p;
    const char *end;
} JCur;

static inline void j_ws(JCur *c)
{
    while (c->p < c->end && (*c->p == ' ' || *c->p == '\t' || *c->p == '\n' || *c->p == '\r')) c->p++;
}

static inline int j_eat(JCur *c, char ch)
{
    j_ws(c);
    if (c->p < c->end && *c->p == ch) { c->p++; return 1; }
    return 0;
}

static inline int j_str(JCur *c, char *out, size_t cap)
{
    j_ws(c);
    if (c->p >= c->end || *c->p != '"') return 0;
    c->p++;
    size_t n = 0;
    while (c->p < c->end && *c->p != '"') {
        char ch = *c->p++;
        if (ch == '\\' && c->p < c->end) {
            char e = *c->p++;
            if (e == 'n') ch = '\n';
            else if (e == 'r') ch = '\r';
            else if (e == 't') ch = '\t';
            else ch = e;
        }
        if (out && n + 1 < cap) out[n++] = ch;
    }
    if (out && cap > 0) out[n] = '\0';
    if (c->p < c->end && *c->p == '"') { c->p++; return 1; }
    return 0;
}

static inline int j_num(JCur *c, float *out)
{
    j_ws(c);
    if (c->p >= c->end) return 0;
    const char *start = c->p;
    float sign = 1.0f;
    if (*c->p == '-') { sign = -1.0f; c->p++; }
    if (c->p >= c->end || (*c->p < '0' || *c->p > '9')) { c->p = start; return 0; }
    float v = 0.0f;
    while (c->p < c->end && *c->p >= '0' && *c->p <= '9') {
        v = v * 10.0f + (float)(*c->p - '0');
        c->p++;
    }
    if (c->p < c->end && *c->p == '.') {
        c->p++;
        float scale = 0.1f;
        while (c->p < c->end && *c->p >= '0' && *c->p <= '9') {
            v += (float)(*c->p - '0') * scale;
            scale *= 0.1f;
            c->p++;
        }
    }
    if (c->p < c->end && (*c->p == 'e' || *c->p == 'E')) {
        c->p++;
        int esign = 1, expv = 0;
        if (c->p < c->end && *c->p == '-') { esign = -1; c->p++; }
        else if (c->p < c->end && *c->p == '+') c->p++;
        while (c->p < c->end && *c->p >= '0' && *c->p <= '9') { expv = expv * 10 + (*c->p - '0'); c->p++; }
        v *= st_powf(10.0f, (float)(esign * expv));
    }
    if (out) *out = sign * v;
    return 1;
}

static inline int j_int(JCur *c, int *out)
{
    float f = 0.0f;
    if (!j_num(c, &f)) return 0;
    if (out) *out = (int)(f >= 0.0f ? (f + 0.5f) : (f - 0.5f));
    return 1;
}

static inline void j_skip(JCur *c)
{
    j_ws(c);
    if (c->p >= c->end) return;
    char ch = *c->p;
    if (ch == '"') { j_str(c, 0, 0); return; }
    if (ch == '{') {
        c->p++;
        if (j_eat(c, '}')) return;
        for (;;) {
            if (!j_str(c, 0, 0)) break;
            if (!j_eat(c, ':')) break;
            j_skip(c);
            if (j_eat(c, ',')) continue;
            j_eat(c, '}');
            break;
        }
        return;
    }
    if (ch == '[') {
        c->p++;
        if (j_eat(c, ']')) return;
        for (;;) {
            j_skip(c);
            if (j_eat(c, ',')) continue;
            j_eat(c, ']');
            break;
        }
        return;
    }
    while (c->p < c->end && *c->p != ',' && *c->p != '}' && *c->p != ']' && *c->p != ' ' && *c->p != '\n' && *c->p != '\r' && *c->p != '\t')
        c->p++;
}

static inline int st_eq(const char *a, const char *b)
{
    while (*a && *b) { if (*a != *b) return 0; a++; b++; }
    return *a == *b;
}

static inline int st_song_from_json(StudioSong *dst, const char *json, size_t len)
{
    StudioSong tmp;
    st_song_init_default(&tmp);
    st_memset(tmp.drums, 0, sizeof(tmp.drums));
    st_memset(tmp.note_count, 0, sizeof(tmp.note_count));

    JCur c = { json, json + len };
    if (!j_eat(&c, '{')) return 0;
    if (j_eat(&c, '}')) { *dst = tmp; return 1; }

    char key[32];
    for (;;) {
        if (!j_str(&c, key, sizeof(key))) return 0;
        if (!j_eat(&c, ':')) return 0;

        if (st_eq(key, "rev")) { int v = 1; j_int(&c, &v); tmp.rev = (uint32_t)(v > 0 ? v : 1); }
        else if (st_eq(key, "title")) j_str(&c, tmp.title, sizeof(tmp.title));
        else if (st_eq(key, "feedback")) j_str(&c, tmp.feedback, sizeof(tmp.feedback));
        else if (st_eq(key, "bpm")) j_num(&c, &tmp.bpm);
        else if (st_eq(key, "steps")) { int v = 14; j_int(&c, &v); tmp.steps_per_bar = (uint8_t)st_clampi(v, 8, ST_MAX_STEPS); }
        else if (st_eq(key, "bars")) { int v = 8; j_int(&c, &v); tmp.bars = (uint8_t)st_clampi(v, 1, ST_MAX_BARS); }
        else if (st_eq(key, "loop")) {
            if (j_eat(&c, '[')) {
                int a = 0, b = 8;
                j_int(&c, &a); j_eat(&c, ','); j_int(&c, &b); j_eat(&c, ']');
                tmp.loop_start = (uint8_t)st_clampi(a, 0, ST_MAX_BARS - 1);
                tmp.loop_end   = (uint8_t)st_clampi(b, 1, ST_MAX_BARS);
            } else j_skip(&c);
        } else if (st_eq(key, "key")) {
            if (j_eat(&c, '[')) {
                int a = 11, b = 1;
                j_int(&c, &a); j_eat(&c, ','); j_int(&c, &b); j_eat(&c, ']');
                tmp.key_root = (uint8_t)(a % 12); tmp.key_minor = b ? 1 : 0;
            } else j_skip(&c);
        } else if (st_eq(key, "vol") || st_eq(key, "pan") || st_eq(key, "knobs")) {
            float *arr = st_eq(key, "vol") ? tmp.vol : (st_eq(key, "pan") ? tmp.pan : tmp.knobs);
            int maxn = st_eq(key, "knobs") ? ST_NUM_KNOBS : ST_NUM_TRACKS;
            if (j_eat(&c, '[')) {
                int i = 0;
                if (!j_eat(&c, ']')) {
                    for (;;) {
                        float fv = 0.0f;
                        if (j_num(&c, &fv) && i < maxn) arr[i] = fv;
                        i++;
                        if (j_eat(&c, ',')) continue;
                        j_eat(&c, ']'); break;
                    }
                }
            } else j_skip(&c);
        } else if (st_eq(key, "mute") || st_eq(key, "solo") || st_eq(key, "marks") || st_eq(key, "bar_steps")) {
            uint8_t *arr = st_eq(key, "mute") ? tmp.mute :
                           (st_eq(key, "solo") ? tmp.solo :
                           (st_eq(key, "marks") ? tmp.bar_mark : tmp.bar_steps));
            int maxn = (st_eq(key, "marks") || st_eq(key, "bar_steps")) ? ST_MAX_BARS : ST_NUM_TRACKS;
            int hi_v = st_eq(key, "bar_steps") ? ST_MAX_STEPS : 2;
            if (j_eat(&c, '[')) {
                int i = 0;
                if (!j_eat(&c, ']')) {
                    for (;;) {
                        int iv = 0;
                        if (j_int(&c, &iv) && i < maxn) arr[i] = (uint8_t)st_clampi(iv, 0, hi_v);
                        i++;
                        if (j_eat(&c, ',')) continue;
                        j_eat(&c, ']'); break;
                    }
                }
            } else j_skip(&c);
        } else if (st_eq(key, "bar_bpm")) {
            if (j_eat(&c, '[')) {
                int i = 0;
                if (!j_eat(&c, ']')) {
                    for (;;) {
                        float fv = 0.0f;
                        if (j_num(&c, &fv) && i < ST_MAX_BARS) tmp.bar_bpm[i] = fv;
                        i++;
                        if (j_eat(&c, ',')) continue;
                        j_eat(&c, ']'); break;
                    }
                }
            } else j_skip(&c);
        } else if (st_eq(key, "drums")) {
            if (j_eat(&c, '[')) {
                if (!j_eat(&c, ']')) {
                    for (;;) {
                        if (j_eat(&c, '[')) {
                            int b = 0, st = 0, ln = 0, v = 0;
                            j_int(&c, &b); j_eat(&c, ','); j_int(&c, &st); j_eat(&c, ',');
                            j_int(&c, &ln); j_eat(&c, ','); j_int(&c, &v); j_eat(&c, ']');
                            if (b >= 0 && b < ST_MAX_BARS && st >= 0 && st < ST_MAX_STEPS && ln >= 0 && ln < ST_DRUM_LANES)
                                tmp.drums[b][st][ln] = (uint8_t)st_clampi(v, 0, 3);
                        } else j_skip(&c);
                        if (j_eat(&c, ',')) continue;
                        j_eat(&c, ']'); break;
                    }
                }
            } else j_skip(&c);
        } else if (st_eq(key, "notes")) {
            if (j_eat(&c, '[')) {
                int m = 0;
                if (!j_eat(&c, ']')) {
                    for (;;) {
                        if (j_eat(&c, '[')) {
                            if (!j_eat(&c, ']')) {
                                for (;;) {
                                    if (j_eat(&c, '[')) {
                                        int b = 0, st = 0, ln = 1, md = 60, v = 100;
                                        j_int(&c, &b); j_eat(&c, ','); j_int(&c, &st); j_eat(&c, ',');
                                        j_int(&c, &ln); j_eat(&c, ','); j_int(&c, &md); j_eat(&c, ',');
                                        j_int(&c, &v); j_eat(&c, ']');
                                        if (m < ST_MEL_TRACKS) st_song_add_note(&tmp, m, b, st, ln, md, v);
                                    } else j_skip(&c);
                                    if (j_eat(&c, ',')) continue;
                                    j_eat(&c, ']'); break;
                                }
                            }
                        } else j_skip(&c);
                        m++;
                        if (j_eat(&c, ',')) continue;
                        j_eat(&c, ']'); break;
                    }
                }
            } else j_skip(&c);
        } else {
            j_skip(&c);
        }

        if (j_eat(&c, ',')) continue;
        j_eat(&c, '}');
        break;
    }

    st_song_sanitize(&tmp);
    *dst = tmp;
    return 1;
}

/* Applique un patch JSON chirurgical (ou un batch d'opérations) sur StudioSong */
static inline int st_apply_patch_cur(StudioSong *s, JCur *c, int depth)
{
    if (depth > 4) return 0;
    if (!j_eat(c, '{')) return 0;
    if (j_eat(c, '}')) return 1;

    char op[32] = { 0 };
    char text[256] = { 0 };
    int has_track = 0, track = 0, has_bar = 0, bar = -1, step = 0, lane = 0, len = 2, midi = 60, vel = 100;
    int has_start = 0, start = 0, has_end = 0, end = 8, mark = 0, knob = 0, steps = 14, bars = 8;
    int has_vol = 0, has_pan = 0, has_mute = 0, has_solo = 0, mute = 0, solo = 0;
    float bpm = 0.0f, vol = 0.0f, pan = 0.0f, fval = 0.0f;

    /* Sauvegarde pointeurs pour listes notes/drums/ops à appliquer après lecture des champs */
    const char *notes_p = 0, *notes_end = 0;
    const char *drums_p = 0, *drums_end = 0;
    const char *ops_p = 0,   *ops_end = 0;

    char key[32];
    for (;;) {
        if (!j_str(c, key, sizeof(key))) return 0;
        if (!j_eat(c, ':')) return 0;

        if (st_eq(key, "op")) j_str(c, op, sizeof(op));
        else if (st_eq(key, "title") || st_eq(key, "text") || st_eq(key, "feedback")) j_str(c, text, sizeof(text));
        else if (st_eq(key, "bpm")) j_num(c, &bpm);
        else if (st_eq(key, "steps")) j_int(c, &steps);
        else if (st_eq(key, "bars")) j_int(c, &bars);
        else if (st_eq(key, "track")) { has_track = 1; j_int(c, &track); }
        else if (st_eq(key, "bar")) { has_bar = 1; j_int(c, &bar); }
        else if (st_eq(key, "step")) j_int(c, &step);
        else if (st_eq(key, "lane")) j_int(c, &lane);
        else if (st_eq(key, "len")) j_int(c, &len);
        else if (st_eq(key, "midi")) j_int(c, &midi);
        else if (st_eq(key, "vel")) j_int(c, &vel);
        else if (st_eq(key, "start")) { has_start = 1; j_int(c, &start); }
        else if (st_eq(key, "end")) { has_end = 1; j_int(c, &end); }
        else if (st_eq(key, "mark")) j_int(c, &mark);
        else if (st_eq(key, "knob")) j_int(c, &knob);
        else if (st_eq(key, "value")) j_num(c, &fval);
        else if (st_eq(key, "vol")) { has_vol = 1; j_num(c, &vol); }
        else if (st_eq(key, "pan")) { has_pan = 1; j_num(c, &pan); }
        else if (st_eq(key, "mute")) { has_mute = 1; j_int(c, &mute); }
        else if (st_eq(key, "solo")) { has_solo = 1; j_int(c, &solo); }
        else if (st_eq(key, "notes")) { j_ws(c); notes_p = c->p; j_skip(c); notes_end = c->p; }
        else if (st_eq(key, "drums")) { j_ws(c); drums_p = c->p; j_skip(c); drums_end = c->p; }
        else if (st_eq(key, "ops"))   { j_ws(c); ops_p   = c->p; j_skip(c); ops_end   = c->p; }
        else j_skip(c);

        if (j_eat(c, ',')) continue;
        j_eat(c, '}');
        break;
    }

    if (st_eq(op, "batch") && ops_p) {
        JCur oc = { ops_p, ops_end };
        if (j_eat(&oc, '[')) {
            if (!j_eat(&oc, ']')) {
                for (;;) {
                    if (!st_apply_patch_cur(s, &oc, depth + 1)) return 0;
                    if (j_eat(&oc, ',')) continue;
                    j_eat(&oc, ']'); break;
                }
            }
        }
        return 1;
    }

    if (st_eq(op, "set_bpm")) {
        if (has_bar && bar >= 0 && bar < ST_MAX_BARS) {
            s->bar_bpm[bar] = (bpm > 0.0f) ? bpm : 0.0f;
        } else if (has_start && has_end) {
            for (int b = st_clampi(start, 0, ST_MAX_BARS - 1); b < st_clampi(end, 1, ST_MAX_BARS); b++)
                s->bar_bpm[b] = (bpm > 0.0f) ? bpm : 0.0f;
        } else if (bpm > 0.0f) {
            s->bpm = bpm;
            st_memset(s->bar_bpm, 0, sizeof(s->bar_bpm));
        }
    } else if (st_eq(op, "set_meter")) {
        uint8_t sv = (steps == 0) ? 0 : (uint8_t)st_clampi(steps, 6, ST_MAX_STEPS);
        if (has_bar && bar >= 0 && bar < ST_MAX_BARS) {
            s->bar_steps[bar] = sv;
        } else if (has_start && has_end) {
            for (int b = st_clampi(start, 0, ST_MAX_BARS - 1); b < st_clampi(end, 1, ST_MAX_BARS); b++)
                s->bar_steps[b] = sv;
        } else if (sv >= 6) {
            s->steps_per_bar = sv;
            st_memset(s->bar_steps, 0, sizeof(s->bar_steps));
        }
    } else if (st_eq(op, "set_bar") && has_bar && bar >= 0 && bar < ST_MAX_BARS) {
        if (steps >= 6 && steps <= ST_MAX_STEPS) s->bar_steps[bar] = (uint8_t)steps;
        if (bpm > 0.0f) s->bar_bpm[bar] = bpm;
    } else if (st_eq(op, "set_bars")) {
        s->bars = (uint8_t)st_clampi(bars, 1, ST_MAX_BARS);
    } else if (st_eq(op, "set_loop")) {
        if (has_start) s->loop_start = (uint8_t)st_clampi(start, 0, s->bars - 1);
        if (has_end)   s->loop_end   = (uint8_t)st_clampi(end, 1, s->bars);
    } else if (st_eq(op, "set_title")) st_copy_str(s->title, text, sizeof(s->title));
    else if (st_eq(op, "set_feedback")) st_copy_str(s->feedback, text, sizeof(s->feedback));
    else if (st_eq(op, "set_bar_mark") && bar >= 0 && bar < ST_MAX_BARS) s->bar_mark[bar] = (uint8_t)st_clampi(mark, 0, 2);
    else if (st_eq(op, "set_knob") && knob >= 0 && knob < ST_NUM_KNOBS) s->knobs[knob] = st_clampf(fval, 0.0f, 1.0f);
    else if (st_eq(op, "set_track") && has_track && track >= 0 && track < ST_NUM_TRACKS) {
        if (has_vol)  s->vol[track]  = st_clampf(vol, 0.0f, 1.5f);
        if (has_pan)  s->pan[track]  = st_clampf(pan, -1.0f, 1.0f);
        if (has_mute) s->mute[track] = mute ? 1 : 0;
        if (has_solo) s->solo[track] = solo ? 1 : 0;
    } else if (st_eq(op, "set_drum")) {
        if (bar >= 0 && bar < ST_MAX_BARS && step >= 0 && step < ST_MAX_STEPS && lane >= 0 && lane < ST_DRUM_LANES)
            s->drums[bar][step][lane] = (uint8_t)st_clampi(vel, 0, 3);
    } else if (st_eq(op, "clear_drums")) {
        if (has_bar && bar >= 0 && bar < ST_MAX_BARS) st_memset(s->drums[bar], 0, sizeof(s->drums[bar]));
        else st_memset(s->drums, 0, sizeof(s->drums));
    } else if (st_eq(op, "set_drums") && drums_p) {
        if (has_bar && bar >= 0 && bar < ST_MAX_BARS) st_memset(s->drums[bar], 0, sizeof(s->drums[bar]));
        else st_memset(s->drums, 0, sizeof(s->drums));
        JCur dc = { drums_p, drums_end };
        if (j_eat(&dc, '[')) {
            if (!j_eat(&dc, ']')) {
                for (;;) {
                    if (j_eat(&dc, '[')) {
                        int b = 0, st = 0, ln = 0, v = 0;
                        j_int(&dc, &b); j_eat(&dc, ','); j_int(&dc, &st); j_eat(&dc, ',');
                        j_int(&dc, &ln); j_eat(&dc, ','); j_int(&dc, &v); j_eat(&dc, ']');
                        if (b >= 0 && b < ST_MAX_BARS && st >= 0 && st < ST_MAX_STEPS && ln >= 0 && ln < ST_DRUM_LANES)
                            s->drums[b][st][ln] = (uint8_t)st_clampi(v, 0, 3);
                    } else j_skip(&dc);
                    if (j_eat(&dc, ',')) continue;
                    j_eat(&dc, ']'); break;
                }
            }
        }
    } else if (st_eq(op, "add_note") && track >= 1 && track <= ST_MEL_TRACKS) {
        st_song_add_note(s, track - 1, bar, step, len, midi, vel);
    } else if (st_eq(op, "del_note") && track >= 1 && track <= ST_MEL_TRACKS) {
        st_song_del_note(s, track - 1, bar, step, midi);
    } else if (st_eq(op, "clear_track") && track >= 1 && track <= ST_MEL_TRACKS) {
        int m = track - 1;
        if (has_bar && bar >= 0 && bar < ST_MAX_BARS) {
            uint16_t w = 0;
            for (uint16_t i = 0; i < s->note_count[m]; i++) {
                if (s->notes[m][i].bar != (uint8_t)bar) s->notes[m][w++] = s->notes[m][i];
            }
            s->note_count[m] = w;
        } else {
            s->note_count[m] = 0;
        }
    } else if (st_eq(op, "set_notes") && track >= 1 && track <= ST_MEL_TRACKS && notes_p) {
        int m = track - 1;
        if (has_bar && bar >= 0 && bar < ST_MAX_BARS) {
            uint16_t w = 0;
            for (uint16_t i = 0; i < s->note_count[m]; i++)
                if (s->notes[m][i].bar != (uint8_t)bar) s->notes[m][w++] = s->notes[m][i];
            s->note_count[m] = w;
        } else {
            s->note_count[m] = 0;
        }
        JCur nc = { notes_p, notes_end };
        if (j_eat(&nc, '[')) {
            if (!j_eat(&nc, ']')) {
                for (;;) {
                    if (j_eat(&nc, '[')) {
                        int b = 0, st = 0, ln = 2, md = 60, v = 100;
                        j_int(&nc, &b); j_eat(&nc, ','); j_int(&nc, &st); j_eat(&nc, ',');
                        j_int(&nc, &ln); j_eat(&nc, ','); j_int(&nc, &md); j_eat(&nc, ',');
                        j_int(&nc, &v); j_eat(&nc, ']');
                        st_song_add_note(s, m, b, st, ln, md, v);
                    } else j_skip(&nc);
                    if (j_eat(&nc, ',')) continue;
                    j_eat(&nc, ']'); break;
                }
            }
        }
    } else if (st_eq(op, "reset_default")) {
        uint32_t rev = s->rev;
        st_song_init_default(s);
        s->rev = rev;
    } else {
        return 0;
    }

    st_song_sanitize(s);
    return 1;
}

static inline int st_apply_patch(StudioSong *s, const char *json, size_t len)
{
    JCur c = { json, json + len };
    return st_apply_patch_cur(s, &c, 0);
}

#endif /* STUDIO_JSON_H */
