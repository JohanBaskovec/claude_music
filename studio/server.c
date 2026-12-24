/*
 * server.c — Serveur autonome 100 % C pur pour studio.johanbaskovec.fr
 *
 * Fonctionnalités :
 *   - Embarque index.html, bridge.js, worklet.js et studio.wasm en un seul binaire ELF.
 *   - État partagé temps réel (StudioSong) persisté atomiquement dans $DATA_DIR/session.json.
 *   - Flux SSE (GET /api/events) : chaque modif API ou tactile est poussée en < 10 ms.
 *   - API JSON sécurisée (Bearer token ou cookie HttpOnly depuis /etc/credstore/studio-token) :
 *       GET  /health
 *       POST /api/auth
 *       GET  /api/state
 *       POST /api/state
 *       POST /api/patch
 *       POST /api/undo
 *       GET  /api/events
 *       GET  /api/export.wav  (rendu natif identique au WASM via studio_dsp.h !)
 *
 * Compilation : cc -O2 -std=gnu11 -Wall -Wextra -pthread -o bin/studio studio/server.c -lm
 */

#define _GNU_SOURCE
#include "studio_dsp.h"
#include "studio_json.h"
#include "assets_gen.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define MAX_REQ_BODY 131072
#define MAX_HDR_BUF   16384
#define JSON_CAP     131072
#define UNDO_DEPTH       32

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cv = PTHREAD_COND_INITIALIZER;

static StudioSong g_song;
static StudioSong g_undo[UNDO_DEPTH];
static int        g_undo_head = 0, g_undo_count = 0;

static char g_token[256];
static size_t g_token_len = 0;
static char g_data_dir[512] = "./studio_data";
static int  g_secure_cookie = 1;
static volatile sig_atomic_t g_stop = 0;

static void on_sig(int sig)
{
    (void)sig;
    g_stop = 1;
    pthread_cond_broadcast(&g_cv);
}

/* Comparaison en temps constant pour prévenir toute attaque temporelle sur le token */
static int ct_eq(const char *a, size_t alen, const char *b, size_t blen)
{
    if (alen != blen || alen == 0) return 0;
    unsigned char diff = 0;
    for (size_t i = 0; i < alen; i++) diff |= (unsigned char)(a[i] ^ b[i]);
    return diff == 0;
}

static int load_token(void)
{
    const char *cdir = getenv("CREDENTIALS_DIRECTORY");
    if (cdir && cdir[0]) {
        char path[640];
        snprintf(path, sizeof(path), "%s/studio-token", cdir);
        FILE *f = fopen(path, "rb");
        if (f) {
            size_t n = fread(g_token, 1, sizeof(g_token) - 1, f);
            fclose(f);
            while (n > 0 && (g_token[n - 1] == '\n' || g_token[n - 1] == '\r' || g_token[n - 1] == ' ')) n--;
            g_token[n] = '\0';
            g_token_len = n;
            return n >= 16;
        }
    }
    const char *env = getenv("STUDIO_TOKEN");
    if (env && env[0]) {
        size_t n = strlen(env);
        if (n >= sizeof(g_token)) n = sizeof(g_token) - 1;
        memcpy(g_token, env, n);
        while (n > 0 && (g_token[n - 1] == '\n' || g_token[n - 1] == '\r')) n--;
        g_token[n] = '\0';
        g_token_len = n;
        return n >= 16;
    }
    return 0;
}

/* Sauvegarde atomique session.json (write tmp -> rename) — appelée sous g_mu */
static void save_session_locked(void)
{
    static char jbuf[JSON_CAP];
    size_t jlen = st_song_to_json(&g_song, jbuf, sizeof(jbuf));
    char tmp_path[640], dst_path[640];
    snprintf(tmp_path, sizeof(tmp_path), "%s/session.json.tmp", g_data_dir);
    snprintf(dst_path, sizeof(dst_path), "%s/session.json", g_data_dir);
    FILE *f = fopen(tmp_path, "wb");
    if (!f) return;
    if (fwrite(jbuf, 1, jlen, f) == jlen && fflush(f) == 0) {
        fclose(f);
        rename(tmp_path, dst_path);
    } else {
        fclose(f);
        unlink(tmp_path);
    }
}

static void load_session_disk(void)
{
    char path[640];
    snprintf(path, sizeof(path), "%s/session.json", g_data_dir);
    FILE *f = fopen(path, "rb");
    if (!f) {
        st_song_init_default(&g_song);
        save_session_locked();
        return;
    }
    char *buf = malloc(JSON_CAP);
    if (!buf) { fclose(f); st_song_init_default(&g_song); return; }
    size_t n = fread(buf, 1, JSON_CAP - 1, f);
    fclose(f);
    buf[n] = '\0';
    if (!st_song_from_json(&g_song, buf, n)) {
        st_song_init_default(&g_song);
        save_session_locked();
    }
    free(buf);
}

static void push_undo_locked(void)
{
    g_undo[g_undo_head] = g_song;
    g_undo_head = (g_undo_head + 1) % UNDO_DEPTH;
    if (g_undo_count < UNDO_DEPTH) g_undo_count++;
}

/* ==================== UTILITAIRES HTTP ==================== */

static int send_all(int fd, const void *data, size_t len)
{
    const unsigned char *p = (const unsigned char *)data;
    while (len > 0) {
        ssize_t w = send(fd, p, len, MSG_NOSIGNAL);
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            return -1;
        }
        p += (size_t)w;
        len -= (size_t)w;
    }
    return 0;
}

static void send_resp(int fd, int status, const char *reason, const char *ctype,
                      const char *extra_hdr, const void *body, size_t blen)
{
    char hdr[1024];
    int hlen = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "X-Content-Type-Options: nosniff\r\n"
        "Referrer-Policy: no-referrer\r\n"
        "Connection: close\r\n"
        "%s"
        "\r\n",
        status, reason, ctype, blen, extra_hdr ? extra_hdr : "");
    if (hlen > 0) send_all(fd, hdr, (size_t)hlen);
    if (body && blen > 0) send_all(fd, body, blen);
}

static const char *find_hdr(const char *hdrs, const char *name, size_t *out_len)
{
    size_t nlen = strlen(name);
    const char *p = hdrs;
    while (*p) {
        const char *eol = strstr(p, "\r\n");
        if (!eol) eol = p + strlen(p);
        if ((size_t)(eol - p) > nlen + 1 && strncasecmp(p, name, nlen) == 0 && p[nlen] == ':') {
            const char *v = p + nlen + 1;
            while (v < eol && (*v == ' ' || *v == '\t')) v++;
            if (out_len) *out_len = (size_t)(eol - v);
            return v;
        }
        if (!*eol) break;
        p = eol + 2;
    }
    return NULL;
}

static int check_auth(const char *hdrs)
{
    size_t alen = 0;
    const char *auth = find_hdr(hdrs, "Authorization", &alen);
    if (auth && alen > 7 && strncasecmp(auth, "Bearer ", 7) == 0) {
        const char *t = auth + 7;
        size_t tl = alen - 7;
        while (tl > 0 && (t[tl - 1] == ' ' || t[tl - 1] == '\t')) tl--;
        if (ct_eq(t, tl, g_token, g_token_len)) return 1;
    }

    size_t clen = 0;
    const char *ck = find_hdr(hdrs, "Cookie", &clen);
    if (ck && clen > 0) {
        const char *p = ck, *end = ck + clen;
        while (p < end) {
            while (p < end && (*p == ' ' || *p == ';')) p++;
            const char *semi = memchr(p, ';', (size_t)(end - p));
            const char *seg_end = semi ? semi : end;
            if ((size_t)(seg_end - p) > 15 && memcmp(p, "studio_session=", 15) == 0) {
                const char *t = p + 15;
                size_t tl = (size_t)(seg_end - t);
                if (ct_eq(t, tl, g_token, g_token_len)) return 1;
            }
            p = semi ? semi + 1 : end;
        }
    }
    return 0;
}

/* ==================== EXPORT WAV 16-BIT NATIF (MÊME DSP QUE LE WASM !) ==================== */

static void handle_export_wav(int fd)
{
    StudioSong snap;
    pthread_mutex_lock(&g_mu);
    snap = g_song;
    pthread_mutex_unlock(&g_mu);

    const int sr = 44100;
    double song_sec = 0.0;
    for (int b = 0; b < snap.bars; b++) {
        song_sec += (double)st_bar_steps(&snap, b) * (60.0 / (double)st_bar_bpm(&snap, b)) * 0.25;
    }
    size_t song_frames = (size_t)(song_sec * (double)sr + 0.5);
    size_t tail_frames = (size_t)(2.2 * (double)sr);
    size_t total_frames = song_frames + tail_frames;
    if (total_frames > (size_t)(240 * sr)) total_frames = (size_t)(240 * sr);

    StudioEngine *eng = calloc(1, sizeof(StudioEngine));
    size_t data_bytes = total_frames * 4; /* 2 ch * 16-bit */
    size_t wav_bytes  = 44 + data_bytes;
    unsigned char *wav = malloc(wav_bytes);
    if (!eng || !wav) {
        free(eng); free(wav);
        send_resp(fd, 500, "Internal Server Error", "text/plain", NULL, "oom\n", 4);
        return;
    }

    st_engine_init(eng, (float)sr);
    eng->playing = 1;
    eng->cur_bar = 0;
    eng->cur_step = 0;
    eng->step_phase = 0.0;
    snap.loop_start = 0;
    snap.loop_end = snap.bars;

    /* En-tête RIFF WAV stéréo 16-bit 44100 Hz */
    uint32_t riff_sz = (uint32_t)(36 + data_bytes);
    uint32_t fmt_sz = 16, srate = (uint32_t)sr, brate = (uint32_t)(sr * 4);
    uint16_t afmt = 1, nch = 2, blk = 4, bps = 16;
    uint32_t dsz = (uint32_t)data_bytes;
    memcpy(wav + 0,  "RIFF", 4); memcpy(wav + 4,  &riff_sz, 4);
    memcpy(wav + 8,  "WAVE", 4); memcpy(wav + 12, "fmt ", 4);
    memcpy(wav + 16, &fmt_sz, 4); memcpy(wav + 20, &afmt, 2);
    memcpy(wav + 22, &nch, 2);   memcpy(wav + 24, &srate, 4);
    memcpy(wav + 28, &brate, 4); memcpy(wav + 32, &blk, 2);
    memcpy(wav + 34, &bps, 2);   memcpy(wav + 36, "data", 4);
    memcpy(wav + 40, &dsz, 4);

    float bl[512], br[512];
    int16_t *pcm = (int16_t *)(wav + 44);
    size_t done = 0;
    while (done < total_frames) {
        int chunk = (int)((total_frames - done > 512) ? 512 : (total_frames - done));
        if (done >= song_frames) eng->playing = 0;
        st_engine_process(eng, &snap, bl, br, chunk);
        for (int i = 0; i < chunk; i++) {
            float l = st_clampf(bl[i], -1.0f, 1.0f);
            float r = st_clampf(br[i], -1.0f, 1.0f);
            pcm[(done + (size_t)i) * 2 + 0] = (int16_t)(l * 32767.0f);
            pcm[(done + (size_t)i) * 2 + 1] = (int16_t)(r * 32767.0f);
        }
        done += (size_t)chunk;
    }

    send_resp(fd, 200, "OK", "audio/wav",
              "Content-Disposition: attachment; filename=\"studio.wav\"\r\nCache-Control: no-store\r\n",
              wav, wav_bytes);
    free(eng);
    free(wav);
}

/* ==================== FLUX SSE TEMPS RÉEL (GET /api/events) ==================== */

static void handle_sse(int fd)
{
    const char *hdr =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/event-stream\r\n"
        "Cache-Control: no-cache, no-store\r\n"
        "X-Accel-Buffering: no\r\n"
        "Connection: keep-alive\r\n"
        "\r\n";
    if (send_all(fd, hdr, strlen(hdr)) < 0) return;

    char *jbuf = malloc(JSON_CAP + 64);
    if (!jbuf) return;

    uint32_t seen_rev = 0;
    while (!g_stop) {
        pthread_mutex_lock(&g_mu);
        if (g_song.rev == seen_rev) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_sec += 15;
            pthread_cond_timedwait(&g_cv, &g_mu, &ts);
        }
        uint32_t cur_rev = g_song.rev;
        size_t jlen = 0;
        if (cur_rev != seen_rev) {
            memcpy(jbuf, "event: state\ndata: ", 19);
            jlen = st_song_to_json(&g_song, jbuf + 19, JSON_CAP);
            jbuf[19 + jlen]     = '\n';
            jbuf[19 + jlen + 1] = '\n';
            jlen += 21;
            seen_rev = cur_rev;
        }
        pthread_mutex_unlock(&g_mu);

        if (jlen > 0) {
            if (send_all(fd, jbuf, jlen) < 0) break;
        } else {
            if (send_all(fd, ": ping\n\n", 8) < 0) break;
        }
    }
    free(jbuf);
}

/* ==================== TRAITEMENT D'UNE CONNEXION CLIENT ==================== */

static void *client_thread(void *arg)
{
    int fd = *(int *)arg;
    free(arg);

    struct timeval tv = { 10, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    char *req = malloc(MAX_HDR_BUF + MAX_REQ_BODY + 1);
    if (!req) { close(fd); return NULL; }

    size_t got = 0;
    char *hdr_end = NULL;
    while (got < MAX_HDR_BUF) {
        ssize_t r = recv(fd, req + got, MAX_HDR_BUF - got, 0);
        if (r <= 0) { free(req); close(fd); return NULL; }
        got += (size_t)r;
        req[got] = '\0';
        hdr_end = strstr(req, "\r\n\r\n");
        if (hdr_end) break;
    }
    if (!hdr_end) {
        send_resp(fd, 431, "Request Header Fields Too Large", "text/plain", NULL, "headers too large\n", 18);
        free(req); close(fd); return NULL;
    }

    size_t hdr_len = (size_t)(hdr_end - req) + 4;
    size_t clen_v = 0;
    size_t cl_hdr_len = 0;
    const char *cl_hdr = find_hdr(req, "Content-Length", &cl_hdr_len);
    if (cl_hdr) {
        char tmp[32];
        size_t cp = cl_hdr_len < 31 ? cl_hdr_len : 31;
        memcpy(tmp, cl_hdr, cp); tmp[cp] = '\0';
        long v = strtol(tmp, NULL, 10);
        if (v < 0 || v > MAX_REQ_BODY) {
            send_resp(fd, 413, "Payload Too Large", "text/plain", NULL, "payload too large\n", 18);
            free(req); close(fd); return NULL;
        }
        clen_v = (size_t)v;
    }

    while (got < hdr_len + clen_v) {
        ssize_t r = recv(fd, req + got, (hdr_len + clen_v) - got, 0);
        if (r <= 0) { free(req); close(fd); return NULL; }
        got += (size_t)r;
    }
    req[hdr_len + clen_v] = '\0';
    const char *body = req + hdr_len;

    /* Ligne de requête : METHOD PATH HTTP/1.x */
    char method[16] = {0}, path[256] = {0};
    sscanf(req, "%15s %255s", method, path);
    char *q = strchr(path, '?');
    if (q) *q = '\0';

    /* ---- Routes publiques (statiques embarquées + /health + /api/auth) ---- */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/health") == 0) {
        send_resp(fd, 200, "OK", "application/json", "Cache-Control: no-store\r\n", "{\"ok\":true}", 11);
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/favicon.ico") == 0) {
        send_resp(fd, 204, "No Content", "image/x-icon", "Cache-Control: public, max-age=86400\r\n", NULL, 0);
    } else if (strcmp(method, "GET") == 0 && (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0)) {
        send_resp(fd, 200, "OK", "text/html; charset=utf-8", "Cache-Control: no-cache\r\n",
                  asset_index_html, asset_index_html_len);
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/bridge.js") == 0) {
        send_resp(fd, 200, "OK", "application/javascript; charset=utf-8", "Cache-Control: no-cache\r\n",
                  asset_bridge_js, asset_bridge_js_len);
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/worklet.js") == 0) {
        send_resp(fd, 200, "OK", "application/javascript; charset=utf-8", "Cache-Control: no-cache\r\n",
                  asset_worklet_js, asset_worklet_js_len);
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/studio.wasm") == 0) {
        send_resp(fd, 200, "OK", "application/wasm", "Cache-Control: no-cache\r\n",
                  asset_studio_wasm, asset_studio_wasm_len);
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/auth") == 0) {
        /* Extrait {"token":"..."} */
        JCur c = { body, body + clen_v };
        char tok[256] = {0};
        if (j_eat(&c, '{')) {
            char key[32];
            while (j_str(&c, key, sizeof(key)) && j_eat(&c, ':')) {
                if (st_eq(key, "token")) j_str(&c, tok, sizeof(tok));
                else j_skip(&c);
                if (!j_eat(&c, ',')) break;
            }
        }
        if (ct_eq(tok, strlen(tok), g_token, g_token_len)) {
            char ck[384];
            snprintf(ck, sizeof(ck),
                "Set-Cookie: studio_session=%s; Path=/; HttpOnly; SameSite=Lax; Max-Age=2592000%s\r\n"
                "Cache-Control: no-store\r\n",
                g_token, g_secure_cookie ? "; Secure" : "");
            send_resp(fd, 200, "OK", "application/json", ck, "{\"ok\":true}", 11);
        } else {
            send_resp(fd, 401, "Unauthorized", "application/json", "Cache-Control: no-store\r\n",
                      "{\"error\":\"invalid_token\"}", 25);
        }
    } else if (strncmp(path, "/api/", 5) == 0) {
        /* Toutes les autres routes API exigent un Bearer token ou cookie valide */
        if (!check_auth(req)) {
            send_resp(fd, 401, "Unauthorized", "application/json", "Cache-Control: no-store\r\n",
                      "{\"error\":\"unauthorized\"}", 24);
        } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/events") == 0) {
            /* Désactive le timeout de lecture pour le flux SSE longue durée */
            struct timeval ztv = { 0, 0 };
            setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &ztv, sizeof(ztv));
            struct timeval stv = { 15, 0 };
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &stv, sizeof(stv));
            free(req);
            handle_sse(fd);
            close(fd);
            return NULL;
        } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/state") == 0) {
            char *jbuf = malloc(JSON_CAP);
            if (jbuf) {
                pthread_mutex_lock(&g_mu);
                size_t jlen = st_song_to_json(&g_song, jbuf, JSON_CAP);
                pthread_mutex_unlock(&g_mu);
                send_resp(fd, 200, "OK", "application/json", "Cache-Control: no-store\r\n", jbuf, jlen);
                free(jbuf);
            }
        } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/state") == 0) {
            StudioSong parsed;
            if (!st_song_from_json(&parsed, body, clen_v)) {
                send_resp(fd, 400, "Bad Request", "application/json", "Cache-Control: no-store\r\n",
                          "{\"error\":\"bad_json\"}", 20);
            } else {
                char *jbuf = malloc(JSON_CAP);
                size_t jlen = 0;
                pthread_mutex_lock(&g_mu);
                push_undo_locked();
                uint32_t next_rev = g_song.rev + 1;
                g_song = parsed;
                g_song.rev = next_rev;
                save_session_locked();
                if (jbuf) jlen = st_song_to_json(&g_song, jbuf, JSON_CAP);
                pthread_cond_broadcast(&g_cv);
                pthread_mutex_unlock(&g_mu);
                send_resp(fd, 200, "OK", "application/json", "Cache-Control: no-store\r\n",
                          jbuf ? jbuf : "{\"ok\":true}", jbuf ? jlen : 11);
                free(jbuf);
            }
        } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/patch") == 0) {
            char *jbuf = malloc(JSON_CAP);
            size_t jlen = 0;
            pthread_mutex_lock(&g_mu);
            StudioSong cand = g_song;
            int ok = st_apply_patch(&cand, body, clen_v);
            if (ok) {
                push_undo_locked();
                cand.rev = g_song.rev + 1;
                g_song = cand;
                save_session_locked();
                if (jbuf) jlen = st_song_to_json(&g_song, jbuf, JSON_CAP);
                pthread_cond_broadcast(&g_cv);
            }
            pthread_mutex_unlock(&g_mu);
            if (ok) {
                send_resp(fd, 200, "OK", "application/json", "Cache-Control: no-store\r\n",
                          jbuf ? jbuf : "{\"ok\":true}", jbuf ? jlen : 11);
            } else {
                send_resp(fd, 400, "Bad Request", "application/json", "Cache-Control: no-store\r\n",
                          "{\"error\":\"bad_patch\"}", 21);
            }
            free(jbuf);
        } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/undo") == 0) {
            char *jbuf = malloc(JSON_CAP);
            size_t jlen = 0;
            pthread_mutex_lock(&g_mu);
            if (g_undo_count > 0) {
                g_undo_head = (g_undo_head + UNDO_DEPTH - 1) % UNDO_DEPTH;
                g_undo_count--;
                uint32_t next_rev = g_song.rev + 1;
                g_song = g_undo[g_undo_head];
                g_song.rev = next_rev;
                save_session_locked();
                pthread_cond_broadcast(&g_cv);
            }
            if (jbuf) jlen = st_song_to_json(&g_song, jbuf, JSON_CAP);
            pthread_mutex_unlock(&g_mu);
            send_resp(fd, 200, "OK", "application/json", "Cache-Control: no-store\r\n",
                      jbuf ? jbuf : "{\"ok\":true}", jbuf ? jlen : 11);
            free(jbuf);
        } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/export.wav") == 0) {
            handle_export_wav(fd);
        } else {
            send_resp(fd, 404, "Not Found", "application/json", NULL, "{\"error\":\"not_found\"}", 21);
        }
    } else {
        send_resp(fd, 404, "Not Found", "text/plain", NULL, "not found\n", 10);
    }

    free(req);
    close(fd);
    return NULL;
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT,  on_sig);
    signal(SIGTERM, on_sig);

    const char *ddir = getenv("DATA_DIR");
    if (ddir && ddir[0]) snprintf(g_data_dir, sizeof(g_data_dir), "%s", ddir);
    mkdir(g_data_dir, 0700);

    const char *insec = getenv("STUDIO_INSECURE_COOKIE");
    if (insec && strcmp(insec, "1") == 0) g_secure_cookie = 0;

    if (!load_token()) {
        fprintf(stderr, "studio: missing token (set CREDENTIALS_DIRECTORY/studio-token or STUDIO_TOKEN >= 16 chars)\n");
        return 1;
    }

    load_session_disk();

    const char *bind_env = getenv("BIND");
    char host[128] = "127.0.0.1";
    int port = 3007;
    if (bind_env && bind_env[0]) {
        const char *colon = strrchr(bind_env, ':');
        if (colon) {
            size_t hl = (size_t)(colon - bind_env);
            if (hl > 0 && hl < sizeof(host)) { memcpy(host, bind_env, hl); host[hl] = '\0'; }
            port = atoi(colon + 1);
        }
    }

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { perror("socket"); return 1; }
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        fprintf(stderr, "studio: invalid BIND address %s\n", host);
        return 1;
    }
    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0) { perror("bind"); return 1; }
    if (listen(srv, 64) < 0) { perror("listen"); return 1; }

    fprintf(stderr, "studio listening on http://%s:%d (data=%s, wasm=%zu bytes)\n",
            host, port, g_data_dir, asset_studio_wasm_len);
    fflush(stderr);

    while (!g_stop) {
        int cfd = accept(srv, NULL, NULL);
        if (cfd < 0) {
            if (errno == EINTR) continue;
            break;
        }
        int *pfd = malloc(sizeof(int));
        if (!pfd) { close(cfd); continue; }
        *pfd = cfd;
        pthread_t th;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&th, &attr, client_thread, pfd) != 0) {
            free(pfd);
            close(cfd);
        }
        pthread_attr_destroy(&attr);
    }

    close(srv);
    return 0;
}
