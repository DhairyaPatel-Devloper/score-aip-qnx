/*
 * demo_drive.c - live ADAS demo: one ECU, a safety AI and a QM AI, sharing
 * one score-aip service
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * A simulated car drives at 50 Hz. Every 20 ms its forward range scan goes to
 * the signed perception model (safety domain: served inline at this thread's
 * priority 30, 10 ms deadline) and the class it returns drives the brakes:
 * CLEAR cruise, CAUTION ease off, BRAKE emergency braking, SENSOR_FAULT a
 * minimal-risk stop. Once a second the LLM planner (QM domain: budgeted
 * SCHED_SPORADIC workers on QNX) writes advice for the current scene with a
 * 400 ms deadline and partial results allowed. Assistant clients load the
 * planner in the background. A timeline then:
 *     8 s  pushes a forged "planner 1.0.0" (different bytes)  -> refused
 *    11 s  pushes a package whose model was edited after signing -> refused
 *    14 s  pushes a package signed by an unknown key            -> refused
 *    17 s  installs signed planner 1.1.0                     -> active
 *    27 s  fails a health check (injected for the demo)      -> rollback to
 *          the approved last-known-good 1.0.0
 *    33 s  blinds the sensor for 1.5 s                       -> SENSOR_FAULT,
 *          minimal-risk stop
 * With -S 1.1.0, perception 1.1.0 runs in shadow from the start: every scan
 * perception 1.0.0 answers is copied to 1.1.0 on a QM worker, which never
 * answers, and the end of the drive says where the two agreed and differed;
 * the brake loop never waits for the shadow.
 * while the dashboard shows perception latency, deadline misses, plans
 * (full or partial), model versions and every lifecycle decision.
 *
 *   demo_drive [-P pkg_dir] [-t seconds] [-n assistants] [-d plan_deadline_ms]
 *              [-p perception_prio] [-H port] [-R hz] [-j] [-q] [-a] [-l] [-T tag]
 *     -P  package directory (installs perception and planner 1.0.0 first)
 *     -S  run that version of perception (from -P) in shadow during the drive
 *     -H  serve the dashboard over HTTP from this process (browser view)
 *     -R  terminal refresh rate (default 10; use 2 on a serial console)
 *     -j  print one JSON state line every 100 ms (for traces and replays)
 *     -q  no terminal dashboard       -a  ASCII only (no UTF-8 drawing)
 *     -l  loop the timeline           -T  tag printed in the summary line
 */
#include "demo_common.h"

#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>

#include "drive_http.h"

#define TICK_MS        20
#define PERC_DEADLINE  10
#define CRUISE_MS      25.0          /* 90 km/h */
#define TIMELINE_S     40.0
#define LAT_RING       4096
#define EV_RING        16

static const char *const k_kinds[] = { "pedestrian", "cyclist", "car", "truck", "debris", "animal" };
static const char *const k_roads[] = { "dry", "wet", "icy" };
static const char *const k_modes[] = { "CRUISE", "CAUTION", "AEB BRAKE", "MRM STOP", "STOPPED" };

typedef struct {
    double   t, v, obst;             /* s, m/s, m to the obstacle (< 0: none) */
    int      kind, road, cls, mode, fault;
    int      raw;                    /* the classifier's own output this tick (-1: no answer) */
    unsigned collisions;
} scene_t;

typedef struct {
    double t;
    char   kind[10];                 /* reject, upgrade, rollback, fault, info */
    char   text[168];                /* the black box line is the longest */
} event_t;

static void aip_snprintf_detail(char *dst, size_t n, const char *src)
{
    snprintf(dst, n, "%.*s", (int)(n - 1), src);
}

static struct {
    pthread_mutex_t mtx;
    scene_t  sc;
    uint64_t lat[LAT_RING];          /* perception round trips, ns */
    uint64_t lat_n, misses, lat_max, lat_last;
    uint64_t jit[LAT_RING];          /* how late each 20 ms tick woke up, ns */
    uint64_t jit_n, jit_max;
    char     plan_text[176], plan_status[12], plan_ver[32];
    double   plan_ms, plan_queue_ms, plan_cpu_ms;
    uint64_t qm_cpu_ns;              /* CPU used by all planner and assistant requests */
    unsigned plan_tokens, plan_n, plan_full, plan_partial, plan_timeout;
    unsigned load_reqs;
    uint64_t load_tokens;
    event_t  ev[EV_RING];
    unsigned ev_n;
    char     ver_perc[32], ver_plan[32], ver_lkg[32];
    char     os[16], qm_sched[96], access[64];
    unsigned qm_queue;
    int      prio_ok;
    int      perc_served_prio, plan_served_prio;  /* priority each ran at inside the service */
    uint64_t model[LAT_RING], ipc[LAT_RING];      /* per answer: time in the model, time around it */
    uint64_t ipc_n;
    unsigned unavail;                /* perception frames with the service away (fail-safe ran) */
    unsigned restarts;               /* service restarts the perception client came back from */
    double   outage_ms;              /* the last one: from the kill (or first failed frame) to an answer */
    double   kill_t, out_since;      /* when -K killed the service; first failed frame of an outage */
    int      dom_out, dom_held;      /* this frame: perception's answer outside its trained domain;
                                        its CLEAR not used because the scan showed the lane occupied */
    unsigned dom_frames, dom_held_n; /* frames outside, frames held by the lane rule */
    char     dom_detail[64];         /* the monitor's latest detail */
} G = { .mtx = PTHREAD_MUTEX_INITIALIZER, .perc_served_prio = -1, .plan_served_prio = -1 };

static atomic_int g_stop, g_plan_gen;
static double g_t0_s;
static int g_assistants = 2, g_plan_deadline = 400, g_prio = 30, g_seconds = 45;
static int g_json, g_quiet, g_ascii, g_loop, g_port, g_render_hz = 10;
static double g_kill_at;            /* -K: SIGKILL the service at this time (s), 0 = never */
static const char *g_pkgs, *g_tag = "drive", *g_shadow;

static double now_s(void) { return (double)scoreai_clock_ns() / 1e9 - g_t0_s; }

static void event(const char *kind, const char *fmt, ...)
{
    va_list ap;
    pthread_mutex_lock(&G.mtx);
    event_t *e = &G.ev[G.ev_n % EV_RING];
    e->t = G.sc.t;
    snprintf(e->kind, sizeof(e->kind), "%s", kind);
    va_start(ap, fmt);
    vsnprintf(e->text, sizeof(e->text), fmt, ap);
    va_end(ap);
    G.ev_n++;
    pthread_mutex_unlock(&G.mtx);
}

/* ---- package lifecycle ------------------------------------------------- */

static int install(scoreai_t c, const char *dir, int approve, char *ver, size_t vlen)
{
    char name[64], v[32];
    int pe = 0, rc = scoreai_pkg_register(c, dir, name, sizeof(name), v, sizeof(v), &pe);
    if (rc == SCOREAI_EOK) rc = scoreai_pkg_verify(c, name, v, &pe);
    if (rc == SCOREAI_EOK) rc = scoreai_pkg_activate(c, name, v, &pe);
    if (rc == SCOREAI_EOK && approve) rc = scoreai_pkg_approve(c, name, v, &pe);
    if (ver) snprintf(ver, vlen, "%s", v);
    if (rc != SCOREAI_EOK)
        fprintf(stderr, "install %s: %s (%s)\n", dir, scoreai_strerror(rc), scoreai_pkg_strerror(pe));
    return rc;
}

/* Try to install a hostile package; it must be refused at register or verify. */
static void attack(scoreai_t c, const char *sub, const char *what)
{
    char dir[512], name[64] = "?", v[32] = "?";
    snprintf(dir, sizeof(dir), "%s/bad/%s", g_pkgs, sub);
    int pe = 0, rc = scoreai_pkg_register(c, dir, name, sizeof(name), v, sizeof(v), &pe);
    const char *stage = "register";
    if (rc == SCOREAI_EOK) {
        stage = "verify";
        rc = scoreai_pkg_verify(c, name, v, &pe);
        if (rc == SCOREAI_EOK) rc = scoreai_pkg_activate(c, name, v, &pe), stage = "activate";
    }
    if (rc == SCOREAI_EOK)
        event("breach", "ACCEPTED %s %s (%s): THIS IS A BUG", name, v, what);
    else
        event("reject", "refused %s %s at %s: %s (%s)", name, v, stage, scoreai_pkg_strerror(pe), what);
}

/* -S: perception <version> from the package directory runs in shadow beside
 * 1.0.0 for the whole drive. The shadow lives in the service's memory, so a
 * crash ends it: its report is taken before the crash test (-K). */
static int g_shadow_on, g_shadow_have, g_shadow_live;   /* _have, _live, _rep, _restarts: under G.mtx */
static unsigned g_shadow_restarts;            /* G.restarts when the shadow was last seen running */
static scoreai_shadow_report_t g_shadow_rep;
static const char *const k_shadow_cls[] = { "CLEAR", "CAUTION", "BRAKE", "SENSOR_FAULT" };

/* The commonest disagreement in a report: the shadow said *said where the
 * active version said *was, n times. 0 when they always agreed. */
static uint32_t shadow_top(const scoreai_shadow_report_t *r, uint32_t *was, uint32_t *said)
{
    uint32_t top = 0;
    *was = *said = 0;
    for (uint32_t i = 0; i < r->classes && i < 4; i++)
        for (uint32_t k = 0; k < r->classes && k < 4; k++)
            if (i != k && r->matrix[i][k] > top) { top = r->matrix[i][k]; *was = i; *said = k; }
    return top;
}

static void shadow_begin(scoreai_t c, const char *version)
{
    char dir[512], name[64], v[32];
    snprintf(dir, sizeof(dir), "%s/perception-%s", g_pkgs, version);
    int pe = 0, rc = scoreai_pkg_register(c, dir, name, sizeof(name), v, sizeof(v), &pe);
    if (rc == SCOREAI_EOK) rc = scoreai_pkg_verify(c, "perception", version, &pe);
    if (rc == SCOREAI_EOK) rc = scoreai_pkg_shadow(c, "perception", version, &pe);
    if (rc == SCOREAI_EOK) g_shadow_on = 1;
    else fprintf(stderr, "shadow perception %s: %s (%s %s)\n", version, scoreai_strerror(rc),
                 scoreai_pkg_strerror(pe), scoreai_pkg_detail(c));
}

static void shadow_event(const scoreai_shadow_report_t *rp)
{
    scoreai_shadow_report_t r = *rp;
    const char *const *cls = k_shadow_cls;
    uint32_t ti, tk, top = shadow_top(&r, &ti, &tk);
    if (top)
        event("shadow", "shadow: perception %s agreed with %s on %llu of %llu scans (%.1f%%); most often %s where %s "
              "said %s (%u)", r.version, r.against, (unsigned long long)r.agree, (unsigned long long)r.frames,
              100.0 * (double)r.agree / (double)r.frames, cls[tk], r.against, cls[ti], top);
    else
        event("shadow", "shadow: perception %s agreed with %s on all %llu scans", r.version, r.against,
              (unsigned long long)r.frames);
}

/* Keeps the latest shadow report, once a second, so the one from before a
 * crash survives it, and puts it on the timeline shortly before the crash
 * test or the end of the drive. */
static void *shadow_thread(void *arg)
{
    (void)arg;
    scoreai_t c = demo_open();
    double t_rep = (g_seconds < TIMELINE_S ? g_seconds : TIMELINE_S) - 1.5;
    if (g_kill_at > 1.0 && g_kill_at - 1.0 < t_rep) t_rep = g_kill_at - 1.0;
    int told = 0;
    while (!atomic_load(&g_stop)) {
        scoreai_shadow_report_t r;
        int pe = 0;
        int ok = scoreai_pkg_shadow_report(c, "perception", &r, &pe) == SCOREAI_EOK;
        pthread_mutex_lock(&G.mtx);
        g_shadow_live = ok && r.watching;          /* a crash ends the shadow; the last report stays */
        if (g_shadow_live) g_shadow_restarts = G.restarts;
        if (ok && r.frames) {
            g_shadow_rep = r;
            g_shadow_have = 1;
        }
        pthread_mutex_unlock(&G.mtx);
        if (!told && now_s() >= t_rep) {
            told = 1;
            pthread_mutex_lock(&G.mtx);
            scoreai_shadow_report_t last = g_shadow_rep;
            int have = g_shadow_have;
            pthread_mutex_unlock(&G.mtx);
            if (have) shadow_event(&last);
        }
        double next = now_s() + 1.0;
        if (!told && next > t_rep) next = t_rep;
        while (!atomic_load(&g_stop) && now_s() < next) demo_sleep_ms(20);
    }
    scoreai_close(c);
    return NULL;
}

static void sleep_to(double t_s)
{
    while (!atomic_load(&g_stop) && now_s() < t_s) demo_sleep_ms(20);
}

static void *ops_thread(void *arg)
{
    (void)arg;
    scoreai_t c = demo_open();
    double base = 0;
    do {
        sleep_to(base + 8);
        if (atomic_load(&g_stop)) break;
        attack(c, "conflict", "forged bytes under a released name and version");
        sleep_to(base + 11);
        attack(c, "bad-model", "model edited after signing");
        sleep_to(base + 14);
        attack(c, "untrusted", "signed by an unknown key");
        sleep_to(base + 17);
        if (atomic_load(&g_stop)) break;
        char dir[512], v[32] = "";
        snprintf(dir, sizeof(dir), "%s/planner-1.1.0", g_pkgs);
        if (install(c, dir, 0, v, sizeof(v)) == SCOREAI_EOK) {
            event("upgrade", "planner %s: signature and hashes verified, activated", v);
            atomic_fetch_add(&g_plan_gen, 1);
        }
        sleep_to(base + 27);
        if (atomic_load(&g_stop)) break;
        char back[32] = "";
        int pe = 0;
        event("health", "health check of planner 1.1.0 failed (injected for the demo)");
        if (scoreai_pkg_rollback(c, "planner", back, sizeof(back), &pe) == SCOREAI_EOK) {
            event("rollback", "rolled back to planner %s, the approved last-known-good", back);
            atomic_fetch_add(&g_plan_gen, 1);
        } else {
            event("info", "rollback refused: %s", scoreai_pkg_strerror(pe));
        }
        sleep_to(base + 33);
        pthread_mutex_lock(&G.mtx);
        G.sc.fault = 1;
        pthread_mutex_unlock(&G.mtx);
        event("fault", "sensor blinded (injected): 75%% of beams dropped");
        sleep_to(base + 34.5);
        pthread_mutex_lock(&G.mtx);
        G.sc.fault = 0;
        pthread_mutex_unlock(&G.mtx);
        sleep_to(base + TIMELINE_S);
        base += TIMELINE_S;
    } while (g_loop && !atomic_load(&g_stop));
    scoreai_close(c);
    return NULL;
}

/* ---- planner (QM) and assistant load ------------------------------------- */

static void scene_prompt(const scene_t *s, char *p, size_t n)
{
    int kmh = (int)(s->v * 3.6 + 0.5);
    kmh = kmh < 20 ? 20 : (kmh > 120 ? 120 : kmh);
    kmh -= kmh % 2;                                   /* training used even speeds */
    if (s->obst > 0) {
        int d = (int)(s->obst + 0.5);
        d = d < 3 ? 3 : (d > 99 ? 99 : d);
        snprintf(p, n, "SCENE %s %dm ego %dkmh %s\n", k_kinds[s->kind], d, kmh, k_roads[s->road]);
    } else {
        snprintf(p, n, "SCENE car 80m left %dkmh %s\n", kmh, k_roads[s->road]);
    }
}

static int load_planner(scoreai_t c, scoreai_session_t *s, char *ver, size_t vlen)
{
    scoreai_model_info_t info;
    int pe = 0, rc = scoreai_load(c, "planner", "^1.0.0", s, &info, &pe);
    if (rc == SCOREAI_EOK) snprintf(ver, vlen, "%s", info.version);
    else snprintf(ver, vlen, "-");
    return rc;
}

static void *planner_thread(void *arg)
{
    (void)arg;
    scoreai_t c = demo_open();
    scoreai_session_t s = 0;
    int gen = -1, have = 0;
    char ver[32] = "-";
    uint64_t next = scoreai_clock_ns();
    while (!atomic_load(&g_stop)) {
        next += 1000000000ull;
        int g = atomic_load(&g_plan_gen);
        if (g != gen) {                               /* a new version became active */
            if (have) scoreai_unload(c, s);
            have = load_planner(c, &s, ver, sizeof(ver)) == SCOREAI_EOK;
            gen = g;
            pthread_mutex_lock(&G.mtx);
            snprintf(G.ver_plan, sizeof(G.ver_plan), "%s", ver);
            pthread_mutex_unlock(&G.mtx);
        }
        if (have) {
            scene_t sc;
            pthread_mutex_lock(&G.mtx);
            sc = G.sc;
            pthread_mutex_unlock(&G.mtx);
            char prompt[128], out[176];
            scene_prompt(&sc, prompt, sizeof(prompt));
            scoreai_request_t rq = { .input = prompt, .input_size = strlen(prompt), .output = out,
                                     .output_capacity = sizeof(out) - 1,
                                     .deadline_ns = scoreai_deadline_from_ms((uint32_t)g_plan_deadline),
                                     .flags = SCOREAI_F_PARTIAL_OK };
            scoreai_result_t r;
            memset(&r, 0, sizeof(r));
            int rc = scoreai_invoke(c, s, &rq, &r);
            size_t n = rc == SCOREAI_EOK || rc == SCOREAI_EPARTIAL ? r.output_size : 0;
            out[n] = '\0';
            if (n && out[n - 1] == '\n') out[n - 1] = '\0';
            pthread_mutex_lock(&G.mtx);
            snprintf(G.plan_text, sizeof(G.plan_text), "%s", n ? out : "(no plan)");
            snprintf(G.plan_status, sizeof(G.plan_status), "%s",
                     rc == SCOREAI_EOK ? "full" : rc == SCOREAI_EPARTIAL ? "partial"
                                       : rc == SCOREAI_ETIMEOUT ? "timeout" : "error");
            snprintf(G.plan_ver, sizeof(G.plan_ver), "%s", ver);
            G.plan_ms = demo_ms(r.total_ns);
            G.plan_cpu_ms = demo_ms(r.cpu_ns);
            if (r.served_prio >= 0) G.plan_served_prio = r.served_prio;
            G.qm_cpu_ns += r.cpu_ns;
            G.plan_queue_ms = demo_ms(r.queue_ns);
            G.plan_tokens = r.progress;
            G.plan_n++;
            G.plan_full += rc == SCOREAI_EOK;
            G.plan_partial += rc == SCOREAI_EPARTIAL;
            G.plan_timeout += rc == SCOREAI_ETIMEOUT;
            pthread_mutex_unlock(&G.mtx);
        }
        demo_sleep_until(next);
    }
    if (have) scoreai_unload(c, s);
    scoreai_close(c);
    return NULL;
}

/* An in-car assistant hammering the same planner with no deadline. */
static void *assistant_thread(void *arg)
{
    unsigned seed = (unsigned)(uintptr_t)arg * 7919u + 17u;
    scoreai_t c = demo_open();
    scoreai_session_t s;
    char ver[32];
    int gen = atomic_load(&g_plan_gen);
    if (load_planner(c, &s, ver, sizeof(ver)) != SCOREAI_EOK) { scoreai_close(c); return NULL; }
    while (!atomic_load(&g_stop)) {
        if (atomic_load(&g_plan_gen) != gen) {
            gen = atomic_load(&g_plan_gen);
            scoreai_unload(c, s);
            if (load_planner(c, &s, ver, sizeof(ver)) != SCOREAI_EOK) break;
        }
        scene_t sc = { 0 };
        seed = seed * 1103515245u + 12345u;
        sc.kind = (int)((seed >> 8) % 6);
        sc.road = (int)((seed >> 12) % 3);
        sc.v = 6.0 + (double)((seed >> 16) % 28);
        sc.obst = 5.0 + (double)((seed >> 4) % 90);
        char prompt[128], out[176];
        scene_prompt(&sc, prompt, sizeof(prompt));
        scoreai_request_t rq = { .input = prompt, .input_size = strlen(prompt), .output = out,
                                 .output_capacity = sizeof(out) - 1 };
        scoreai_result_t r;
        memset(&r, 0, sizeof(r));
        if (scoreai_invoke(c, s, &rq, &r) == SCOREAI_EOK) {
            pthread_mutex_lock(&G.mtx);
            G.load_reqs++;
            G.load_tokens += r.progress;
            G.qm_cpu_ns += r.cpu_ns;
            pthread_mutex_unlock(&G.mtx);
        }
    }
    scoreai_unload(c, s);
    scoreai_close(c);
    return NULL;
}

/* ---- dashboard ----------------------------------------------------------- */

typedef struct { uint64_t p50, p99, jit_p99, model_p50, ipc_p50; } pstats_t;

/* Percentiles of round trips and wake-up lateness. The rings are copied
 * under the lock and sorted outside it, so the safety loop never waits for a
 * sort (that matters on a slow, emulated target). */
static void pstats(pstats_t *o)
{
    static uint64_t lt[LAT_RING], jt[LAT_RING], mt[LAT_RING], it[LAT_RING];
    pthread_mutex_lock(&G.mtx);
    size_t n = G.lat_n < LAT_RING ? (size_t)G.lat_n : LAT_RING;
    size_t m = G.jit_n < LAT_RING ? (size_t)G.jit_n : LAT_RING;
    size_t k = G.ipc_n < LAT_RING ? (size_t)G.ipc_n : LAT_RING;
    memcpy(lt, G.lat, n * sizeof(uint64_t));
    memcpy(jt, G.jit, m * sizeof(uint64_t));
    memcpy(mt, G.model, k * sizeof(uint64_t));
    memcpy(it, G.ipc, k * sizeof(uint64_t));
    pthread_mutex_unlock(&G.mtx);
    o->p50 = demo_pct(lt, n, 0.50);
    o->p99 = demo_pct(lt, n, 0.99);
    o->jit_p99 = demo_pct(jt, m, 0.99);
    o->model_p50 = demo_pct(mt, k, 0.50);
    o->ipc_p50 = demo_pct(it, k, 0.50);
}

static void json_escape(char *dst, size_t n, const char *s)
{
    size_t o = 0;
    for (; *s && o + 7 < n; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') { dst[o++] = '\\'; dst[o++] = (char)ch; }
        else if (ch < 0x20) o += (size_t)snprintf(dst + o, n - o, "\\u%04x", ch);
        else dst[o++] = (char)ch;
    }
    dst[o] = '\0';
}

/* State as one JSON object (also the SSE payload and the trace format). */
static size_t state_json(char *b, size_t n, unsigned *ev_sent)
{
    pstats_t ps;
    char plan[360], esc[340];
    size_t o = 0;
    pstats(&ps);
    pthread_mutex_lock(&G.mtx);
    json_escape(plan, sizeof(plan), G.plan_text);
    char domesc[136];
    json_escape(domesc, sizeof(domesc), G.dom_detail);
    o += (size_t)snprintf(b + o, n - o,
        "{\"t\":%.2f,\"os\":\"%s\",\"tag\":\"%s\",\"v\":%.2f,\"obst\":%.1f,\"kind\":\"%s\",\"road\":\"%s\","
        "\"cls\":\"%s\",\"raw\":\"%s\",\"mode\":\"%s\",\"fault\":%d,\"collisions\":%u,"
        "\"perc\":{\"n\":%llu,\"last_us\":%.1f,\"p50_us\":%.1f,\"p99_us\":%.1f,\"max_us\":%.1f,"
        "\"misses\":%llu,\"deadline_ms\":%d,\"prio\":%d,\"rt\":%d,\"served_prio\":%d,\"jit_p99_us\":%.1f,\"jit_max_us\":%.1f,"
        "\"model_p50_us\":%.1f,\"ipc_p50_us\":%.1f,\"unavail\":%u},"
        "\"dom\":{\"out\":%d,\"held\":%d,\"frames\":%u,\"held_frames\":%u,\"detail\":\"%s\"},"
        "\"plan\":{\"text\":\"%s\",\"status\":\"%s\",\"ver\":\"%s\",\"ms\":%.1f,\"queue_ms\":%.1f,\"cpu_ms\":%.1f,\"served_prio\":%d,"
        "\"tokens\":%u,\"n\":%u,\"full\":%u,\"partial\":%u,\"timeout\":%u,\"deadline_ms\":%d},"
        "\"load\":{\"clients\":%d,\"reqs\":%u,\"tokens\":%llu,\"qm_cpu_pct\":%.1f},",
        G.sc.t, G.os, g_tag, G.sc.v, G.sc.obst, k_kinds[G.sc.kind], k_roads[G.sc.road],
        G.sc.cls >= 0 ? demo_classes[G.sc.cls] : "MISS", G.sc.raw >= 0 ? demo_classes[G.sc.raw] : "MISS",
        k_modes[G.sc.mode], G.sc.fault, G.sc.collisions,
        (unsigned long long)G.lat_n, (double)G.lat_last / 1e3, (double)ps.p50 / 1e3, (double)ps.p99 / 1e3,
        (double)G.lat_max / 1e3, (unsigned long long)G.misses, PERC_DEADLINE, g_prio, G.prio_ok, G.perc_served_prio,
        (double)ps.jit_p99 / 1e3, (double)G.jit_max / 1e3, (double)ps.model_p50 / 1e3, (double)ps.ipc_p50 / 1e3,
        G.unavail, G.dom_out, G.dom_held, G.dom_frames, G.dom_held_n, domesc,
        plan, G.plan_status, G.plan_ver, G.plan_ms, G.plan_queue_ms, G.plan_cpu_ms, G.plan_served_prio, G.plan_tokens, G.plan_n,
        G.plan_full, G.plan_partial, G.plan_timeout, g_plan_deadline,
        g_assistants, G.load_reqs, (unsigned long long)G.load_tokens,
        G.sc.t > 0 ? (double)G.qm_cpu_ns / 1e9 / G.sc.t * 100.0 : 0.0);
    json_escape(esc, sizeof(esc), G.qm_sched);
    o += (size_t)snprintf(b + o, n - o, "\"svc\":{\"version\":\"%s\",\"restarts\":%u,\"outage_ms\":%.1f,"
                          "\"qm_sched\":\"%s\",", SCOREAI_VERSION_STRING, G.restarts, G.outage_ms, esc);
    json_escape(esc, sizeof(esc), G.access);
    o += (size_t)snprintf(b + o, n - o,
        "\"access\":\"%s\"},\"models\":{\"perception\":\"%s\",\"planner\":\"%s\",\"lkg\":\"%s\"},",
        esc, G.ver_perc, G.ver_plan, G.ver_lkg);
    if (g_shadow_have) {                          /* -S: the live comparison, for the dashboard */
        const scoreai_shadow_report_t *r = &g_shadow_rep;
        uint32_t was, said, top = shadow_top(r, &was, &said);
        o += (size_t)snprintf(b + o, n - o,
            "\"shadow\":{\"live\":%d,\"ver\":\"%s\",\"against\":\"%s\",\"n\":%llu,\"agree\":%llu,"
            "\"dropped\":%llu,\"p99_us\":%u,\"top_n\":%u,\"top_was\":\"%s\",\"top_said\":\"%s\"},",
            g_shadow_live && G.restarts == g_shadow_restarts, r->version, r->against, (unsigned long long)r->frames, (unsigned long long)r->agree,
            (unsigned long long)r->dropped, (unsigned)r->p99_us, top, k_shadow_cls[was], k_shadow_cls[said]);
    }
    o += (size_t)snprintf(b + o, n - o, "\"lat\":[");
    size_t have = G.lat_n < 50 ? (size_t)G.lat_n : 50;
    for (size_t i = 0; i < have && o + 16 < n; i++) {
        uint64_t v = G.lat[(G.lat_n - have + i) % LAT_RING];
        o += (size_t)snprintf(b + o, n - o, "%s%.0f", i ? "," : "", (double)v / 1e3);
    }
    o += (size_t)snprintf(b + o, n - o, "],\"events\":[");
    /* With ev_sent: only new events. Without: the last 8, so a browser that
     * connects late, or a trace replay, still sees recent decisions. */
    unsigned first = G.ev_n > 8 ? G.ev_n - 8 : 0;
    if (ev_sent) first = *ev_sent > (G.ev_n > EV_RING ? G.ev_n - EV_RING : 0) ? *ev_sent
                                                                               : (G.ev_n > EV_RING ? G.ev_n - EV_RING : 0);
    for (unsigned i = first; i < G.ev_n && o + 400 < n; i++) {
        event_t *e = &G.ev[i % EV_RING];
        json_escape(esc, sizeof(esc), e->text);
        o += (size_t)snprintf(b + o, n - o, "%s{\"t\":%.1f,\"kind\":\"%s\",\"text\":\"%s\"}",
                              i > first ? "," : "", e->t, e->kind, esc);
    }
    if (ev_sent) *ev_sent = G.ev_n;
    pthread_mutex_unlock(&G.mtx);
    o += (size_t)snprintf(b + o, n - o, "]}");
    return o;
}

static const char *spark(uint64_t ns)
{
    static const char *const u[] = { "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█" };
    static const char *const a[] = { "_", ".", "-", "~", "=", "+", "*", "#" };
    double us = (double)ns / 1e3, l = us < 10 ? 0 : log10(us / 10.0) / 3.0;   /* 10 us .. 10 ms */
    int i = (int)(l * 7.99);
    i = i < 0 ? 0 : (i > 7 ? 7 : i);
    return g_ascii ? a[i] : u[i];
}

static void render(void)
{
    pstats_t ps;
    char road[256];
    size_t o = 0;
    pstats(&ps);
    pthread_mutex_lock(&G.mtx);
    scene_t s = G.sc;
    const char *col = s.cls == 2 ? "\033[1;31m" : s.cls == 1 ? "\033[1;33m" : s.cls == 3 ? "\033[1;35m"
                    : "\033[1;32m";
    int pos = s.obst > 0 && s.obst < 120 ? (int)(s.obst / 120.0 * 56) : -1;
    o += (size_t)snprintf(road + o, sizeof(road) - o, "%s", g_ascii ? ">" : "▶");
    for (int i = 0; i < 56; i++)
        o += (size_t)snprintf(road + o, sizeof(road) - o, "%s",
                              i == pos ? (g_ascii ? "#" : "█") : (g_ascii ? "-" : "━"));
    printf("\033[H");
    printf(" \033[1mscore-aip\033[0m  S-CORE AI Platform on %s  ·  live ADAS demo  ·  t=%5.1f s\033[K\n",
           G.os, s.t);
    printf(" %s  %s\033[K\n", road, s.obst > 0 ? "" : "clear road");
    printf("  %-11s %5.1f km/h   obstacle %s%5.1f m%s (%s, %s road)   %s%-10s\033[0m %s\033[K\n",
           "", s.v * 3.6, s.obst > 0 ? "" : "  ", s.obst > 0 ? s.obst : 0.0, s.obst > 0 ? "" : "",
           k_kinds[s.kind], k_roads[s.road], col, s.cls >= 0 ? demo_classes[s.cls] : "MISS", k_modes[s.mode]);
    printf("\033[K\n \033[1mPERCEPTION\033[0m  safety domain · prio %d%s · 50 Hz · deadline %d ms\033[K\n",
           g_prio, G.prio_ok ? "" : " (no RT permission)", PERC_DEADLINE);
    printf("   last %.3f ms  p50 %.3f  p99 %.3f  max %.3f   misses \033[1m%llu\033[0m / %llu   collisions %u\033[K\n",
           (double)G.lat_last / 1e6, (double)ps.p50 / 1e6, (double)ps.p99 / 1e6, (double)G.lat_max / 1e6,
           (unsigned long long)G.misses, (unsigned long long)G.lat_n, s.collisions);
    printf("   tick wake-up lateness: p99 %.3f ms, max %.3f ms   ran inside the service at prio %d%s\033[K\n",
           (double)ps.jit_p99 / 1e6, (double)G.jit_max / 1e6, G.perc_served_prio,
           G.prio_ok && G.perc_served_prio == g_prio ? " (inherited)" : "");
    printf("   median answer: model %.3f ms + trip through the service %.3f ms", (double)ps.model_p50 / 1e6,
           (double)ps.ipc_p50 / 1e6);
    if (G.restarts)
        printf("  ·  service restarts %u, last back in %.0f ms (%u fail-safe frames)", G.restarts,
               G.outage_ms, G.unavail);
    printf("\033[K\n   ");
    size_t have = G.lat_n < 60 ? (size_t)G.lat_n : 60;
    for (size_t i = 0; i < have; i++) printf("%s", spark(G.lat[(G.lat_n - have + i) % LAT_RING]));
    printf("  (10 us .. 10 ms, log)\033[K\n\033[K\n");
    printf(" \033[1mPLANNER\033[0m  QM domain · %s\033[K\n", G.qm_sched);
    printf("   v%-6s %-7s %6.1f ms (queued %5.1f, CPU %5.1f)  \"%.52s\"\033[K\n", G.plan_ver, G.plan_status,
           G.plan_ms, G.plan_queue_ms, G.plan_cpu_ms, G.plan_text);
    printf("   deadline %d ms, partial ok: %u plans, %u full, %u partial, %u timeout  ·  %d assistants: %u reqs\033[K\n",
           g_plan_deadline, G.plan_n, G.plan_full, G.plan_partial, G.plan_timeout, g_assistants, G.load_reqs);
    printf("   all LLM work so far used %.0f%% of one CPU core (per-thread CPU clocks)\033[K\n",
           s.t > 0 ? (double)G.qm_cpu_ns / 1e9 / s.t * 100.0 : 0.0);
    printf("\033[K\n \033[1mMODELS\033[0m  perception %s  ·  planner %s (last-known-good %s)  ·  %s\033[K\n",
           G.ver_perc, G.ver_plan, G.ver_lkg, G.access);
    printf(" \033[1mEVENTS\033[0m\033[K\n");
    for (unsigned k = 0; k < 6; k++) {
        if (k >= G.ev_n) { printf("\033[K\n"); continue; }
        event_t *e = &G.ev[(G.ev_n - 1 - k) % EV_RING];
        const char *ec = !strcmp(e->kind, "reject") || !strcmp(e->kind, "breach") ? "\033[31m"
                       : !strcmp(e->kind, "upgrade") ? "\033[32m"
                       : !strcmp(e->kind, "rollback") || !strcmp(e->kind, "health") ? "\033[33m"
                       : !strcmp(e->kind, "fault") ? "\033[35m" : "";
        printf("   %5.1fs  %s%.96s\033[0m\033[K\n", e->t, ec, e->text);
    }
    pthread_mutex_unlock(&G.mtx);
    fflush(stdout);
}

static void *ui_thread(void *arg)
{
    (void)arg;
    static char js[16384];
    unsigned tick = 0, every = g_render_hz >= 10 ? 1 : (unsigned)(10 / (g_render_hz < 1 ? 1 : g_render_hz));
    if (!g_quiet && !g_json) printf("\033[2J");
    while (!atomic_load(&g_stop)) {
        demo_sleep_ms(100);
        if (!g_quiet && !g_json && tick++ % every == 0) render();
        if (g_json || g_port) {
            size_t n = state_json(js, sizeof(js), NULL);
            if (g_json) { fwrite(js, 1, n, stdout); fputc('\n', stdout); fflush(stdout); }
            if (g_port) drive_http_publish(js, n);
        }
    }
    return NULL;
}

/* ---- crash test -------------------------------------------------------- */

/* -K: at g_kill_at, SIGKILL the service as a crash would. The supervisor
 * (score-aip -W) starts a new one and every client library reconnects on
 * its next call; the perception loop runs its fail-safe meanwhile. */
static void *kill_thread(void *arg)
{
    (void)arg;
    sleep_to(g_kill_at);
    if (atomic_load(&g_stop)) return NULL;
    scoreai_t c;
    scoreai_status_t st;
    if (scoreai_open(&c, getenv("SCOREAI_PATH")) != SCOREAI_EOK) return NULL;
    int rc = scoreai_status(c, &st);
    scoreai_close(c);
    if (rc != SCOREAI_EOK) return NULL;
    if (!st.supervised) {
        event("info", "crash test skipped: the service is not supervised (start it with score-aip -W)");
        return NULL;
    }
    pthread_mutex_lock(&G.mtx);
    G.kill_t = now_s();
    pthread_mutex_unlock(&G.mtx);
    event("fault", "crash test: score-aip (pid %d) killed with SIGKILL", (int)st.server_pid);
    kill((pid_t)st.server_pid, SIGKILL);
    /* Off the safety loop: once a new service answers, ask what its black
     * box says about the one that died (at most 5 s). */
    for (int i = 0; i < 100 && !atomic_load(&g_stop); i++) {
        demo_sleep_ms(50);
        scoreai_status_t st2;
        if (scoreai_open(&c, getenv("SCOREAI_PATH")) != SCOREAI_EOK) continue;
        rc = scoreai_status(c, &st2);
        scoreai_close(c);
        if (rc == SCOREAI_EOK && st2.server_pid != st.server_pid) {
            if (st2.last_crash[0]) event("info", "black box: %s", st2.last_crash);
            break;
        }
    }
    return NULL;
}

/* ---- vehicle and perception (the safety loop) ---------------------------- */

/* Decision arbitration, fast attack and slow release: a more severe class
 * (or a sensor fault) takes effect on the first frame; a milder one only
 * after RELEASE_TICKS frames in a row that all say something milder, and
 * then at the most severe of them. One noisy frame can raise caution but
 * never lower it. A frame with no answer counts as CAUTION. */
#define RELEASE_TICKS 25                     /* 500 ms at 50 Hz */
#define RESUME_S      2.0                    /* no speeding up until 2 s after a warning */
static int arbitrate(int raw, int *dec, int *calm, int *calm_max)
{
    int r = raw < 0 ? 1 : raw;
    if (r == 3 || r > *dec) {
        *dec = r;
        *calm = 0;
    } else if (r < *dec) {
        if (*calm == 0 || r > *calm_max) *calm_max = r;
        if (++*calm >= RELEASE_TICKS) {
            *dec = *calm_max;
            *calm = 0;
        }
    } else {
        *calm = 0;
    }
    return *dec;
}

/* A fixed rule on the scan itself, used when perception's answer is outside
 * its trained domain: is any return inside the ego lane (1.6 m either side)
 * closer than ahead_m? Same beam geometry as demo_scan(). */
#define LANE_RULE_M 20.0
static int lane_clear(const float *x, double ahead_m)
{
    for (int i = 0; i < 64; i++) {
        if (x[i] <= 0.0f) continue;                    /* no return */
        double a = (-30.0 + 60.0 * i / 63.0) * M_PI / 180.0;
        if (fabs(x[i] * sin(a)) < 1.6 && x[i] * cos(a) < ahead_m) return 0;
    }
    return 1;
}

static void step(scene_t *s, int cls, double dt, double *stopped_for, double *clear_for, double *calm_for,
                 unsigned *rng)
{
    double a;
    if (cls == 3 || (s->mode == 3 && s->fault)) s->mode = 3;               /* fault: minimal-risk stop */
    else if (cls == 2) s->mode = 2;
    else if (cls == 1) s->mode = 1;
    else if (cls == 0) s->mode = 0;
    else s->mode = s->mode < 1 ? 1 : s->mode;                               /* miss: fail towards caution */
    *calm_for = s->mode == 0 ? *calm_for + dt : 0;
    switch (s->mode) {
    case 3: a = -4.0; break;
    case 2: a = -8.0; break;
    case 1: a = -3.0; break;
    default: a = s->v < CRUISE_MS && *calm_for > RESUME_S ? 1.5 : 0.0; break;   /* like ACC resume */
    }
    s->v += a * dt;
    if (s->v < 0) s->v = 0;
    if (s->v > CRUISE_MS && a >= 0) s->v = CRUISE_MS;
    if (s->v < 0.05 && s->mode != 0) s->mode = s->mode == 3 ? 3 : 4;
    if (s->obst > 0) {
        s->obst -= s->v * dt;
        if (s->obst <= 0.5) {
            s->collisions++;
            s->obst = -1;
        } else if (s->v < 0.2 && s->obst < 15) {
            if ((*stopped_for += dt) > 1.5) { s->obst = -1; *stopped_for = 0; }   /* it moves away */
        } else {
            *stopped_for = 0;
        }
    } else if ((*clear_for += dt) > 2.5) {
        *clear_for = 0;
        *rng = *rng * 1103515245u + 12345u;
        s->obst = 70.0 + (double)((*rng >> 8) % 40);
        s->kind = (int)((*rng >> 16) % 6);
        s->road = (s->road + 1) % 3;
    }
}

static void on_sig(int s) { (void)s; atomic_store(&g_stop, 1); }

static void usage(void)
{
    fprintf(stderr, "usage: demo_drive [-P pkg_dir] [-t seconds] [-n assistants] [-d plan_deadline_ms]\n"
                    "                  [-p prio] [-H port] [-R hz] [-j] [-q] [-a] [-l] [-T tag] [-K kill_at_s]\n"
                    "                  [-S shadow_version]\n"
                    "  -K  crash test: SIGKILL the (supervised) service at this time\n"
                    "  -S  run this perception version from -P in shadow beside 1.0.0 during the drive\n");
}

int main(int argc, char **argv)
{
    int opt;
    while ((opt = getopt(argc, argv, "P:t:n:d:p:H:R:jqalT:K:S:h")) != -1) {
        switch (opt) {
        case 'P': g_pkgs = optarg; break;
        case 't': g_seconds = atoi(optarg); break;
        case 'n': g_assistants = atoi(optarg); break;
        case 'd': g_plan_deadline = atoi(optarg); break;
        case 'p': g_prio = atoi(optarg); break;
        case 'H': g_port = atoi(optarg); break;
        case 'R': g_render_hz = atoi(optarg); break;
        case 'j': g_json = 1; break;
        case 'q': g_quiet = 1; break;
        case 'a': g_ascii = 1; break;
        case 'l': g_loop = 1; break;
        case 'T': g_tag = optarg; break;
        case 'K': g_kill_at = atof(optarg); break;
        case 'S': g_shadow = optarg; break;
        default: usage(); return opt == 'h' ? 0 : 2;
        }
    }
    if (!g_pkgs) g_pkgs = getenv("SCOREAI_PKGS");
    if (g_assistants < 0) g_assistants = 0;
    if (g_assistants > 8) g_assistants = 8;
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGPIPE, SIG_IGN);

    scoreai_t c = demo_open();
    scoreai_status_t st;
    if (scoreai_status(c, &st) != SCOREAI_EOK) { fprintf(stderr, "service not answering\n"); return 1; }
    snprintf(G.os, sizeof(G.os), "%s", st.os);
    snprintf(G.qm_sched, sizeof(G.qm_sched), "%s", st.qm_sched);
    snprintf(G.access, sizeof(G.access), "%s", st.access);
    if (g_pkgs) {                                      /* known starting point: 1.0.0, approved */
        char dir[512];
        snprintf(dir, sizeof(dir), "%s/perception-1.0.0", g_pkgs);
        install(c, dir, 1, NULL, 0);
        snprintf(dir, sizeof(dir), "%s/planner-1.0.0", g_pkgs);
        install(c, dir, 1, NULL, 0);
        if (g_shadow) shadow_begin(c, g_shadow);
    }
    scoreai_session_t ps;
    scoreai_model_info_t pinfo;
    int pe = 0;
    if (scoreai_load(c, "perception", "^1.0.0", &ps, &pinfo, &pe) != SCOREAI_EOK) {
        fprintf(stderr, "cannot load perception: %s (run with -P models/packages)\n", scoreai_pkg_strerror(pe));
        return 1;
    }
    snprintf(G.ver_perc, sizeof(G.ver_perc), "%s", pinfo.version);
    snprintf(G.ver_lkg, sizeof(G.ver_lkg), "1.0.0");
    snprintf(G.ver_plan, sizeof(G.ver_plan), "-");
    snprintf(G.plan_status, sizeof(G.plan_status), "-");
    snprintf(G.plan_ver, sizeof(G.plan_ver), "-");
    G.sc.obst = 85.0;
    G.sc.v = CRUISE_MS;
    G.sc.kind = 0;
    if (g_port && drive_http_start(g_port) != 0) fprintf(stderr, "http: cannot listen on %d\n", g_port);

    g_t0_s = (double)scoreai_clock_ns() / 1e9;
    if (g_shadow_on)
        event("shadow", "perception %s runs in shadow beside %s: it sees every scan and never answers", g_shadow,
              G.ver_perc);
    pthread_t ui, plan, ops, kt, shw, as[8];
    /* join only the threads that started (g_kill_at and g_pkgs are globals) */
    int kt_on = 0, ops_on = 0, shw_on = 0, n_as = 0;
    if (pthread_create(&ui, NULL, ui_thread, NULL) != 0 ||
        pthread_create(&plan, NULL, planner_thread, NULL) != 0) {
        fprintf(stderr, "demo_drive: cannot start threads\n");
        return 1;
    }
    if (g_kill_at > 0) kt_on = pthread_create(&kt, NULL, kill_thread, NULL) == 0;
    if (g_pkgs) ops_on = pthread_create(&ops, NULL, ops_thread, NULL) == 0;
    if (g_shadow_on) shw_on = pthread_create(&shw, NULL, shadow_thread, NULL) == 0;
    for (int i = 0; i < g_assistants; i++)
        if (pthread_create(&as[n_as], NULL, assistant_thread, (void *)(uintptr_t)(i + 1)) == 0) n_as++;
    event("info", "perception %s (safety, prio %d) and planner (QM) loaded; %d assistant client%s",
          G.ver_perc, g_prio, g_assistants, g_assistants == 1 ? "" : "s");

    G.prio_ok = demo_set_prio(g_prio) == 0;          /* the safety loop runs real-time */
    unsigned rng = 2026;
    double stopped_for = 0, clear_for = 0, calm_for = RESUME_S + 1;
    uint64_t next = scoreai_clock_ns();
    int last_cls = 0, dec = 0, calm = 0, calm_max = 0;
    while (!atomic_load(&g_stop) && (g_loop || now_s() < g_seconds)) {
        uint64_t woke = scoreai_clock_ns();
        uint64_t late = woke > next ? woke - next : 0;      /* next = when this tick was due */
        next += (uint64_t)TICK_MS * 1000000ull;
        scene_t s;
        pthread_mutex_lock(&G.mtx);
        s = G.sc;
        pthread_mutex_unlock(&G.mtx);
        float x[65], y[4];
        demo_scan(x, s.obst > 0 ? s.obst : 0, s.v);
        if (s.fault)
            for (int i = 0; i < 64; i++) {
                rng = rng * 1103515245u + 12345u;
                if ((rng >> 16) % 4) x[i] = 0.0f;       /* mass dropout */
            }
        scoreai_request_t rq = { .input = x, .input_size = sizeof(x), .output = y, .output_capacity = sizeof(y),
                                 .deadline_ns = scoreai_deadline_from_ms(PERC_DEADLINE) };
        scoreai_result_t r;
        memset(&r, 0, sizeof(r));
        int rc = scoreai_invoke(c, ps, &rq, &r);
        /* service away: the fail-safe answers. Until the first good answer after
         * an outage, a failed frame is still the outage (the reconnect that
         * restores the session can use up that frame's deadline), not a miss. */
        int unav = rc == SCOREAI_EUNAVAIL || (rc != SCOREAI_EOK && G.out_since > 0);
        int raw = rc == SCOREAI_EOK ? demo_argmax4(y) : -1;
        int cls = arbitrate(raw, &dec, &calm, &calm_max);
        /* Operating-domain monitor: outside the speeds and scans perception was
         * trained on, its CLEAR is not used alone: the car may move only if the
         * scan itself shows the lane clear for LANE_RULE_M, else it eases off
         * and holds. CAUTION and BRAKE are followed as given (the safe side). */
        int outside = rc == SCOREAI_EOK && (r.monitor & (SCOREAI_MON_BOUNDS | SCOREAI_MON_NOVEL)) != 0;
        int held = outside && cls == 0 && !lane_clear(x, LANE_RULE_M);
        if (held) cls = 1;
        int miss = !unav && (rc != SCOREAI_EOK || r.total_ns > (uint64_t)PERC_DEADLINE * 1000000ull);
        int back = 0;
        unsigned out_frames = 0;
        double out_ms = 0;
        pthread_mutex_lock(&G.mtx);
        if (unav) {
            G.unavail++;
            if (G.out_since == 0) G.out_since = now_s();
        } else {
            G.lat[G.lat_n % LAT_RING] = r.total_ns;
            G.lat_n++;
        }
        if (rc == SCOREAI_EOK) {
            G.model[G.ipc_n % LAT_RING] = r.latency_ns;
            G.ipc[G.ipc_n % LAT_RING] = r.total_ns > r.latency_ns ? r.total_ns - r.latency_ns : 0;
            G.ipc_n++;
            if (G.out_since > 0) {                    /* first answer after an outage */
                double from = G.kill_t > 0 && G.kill_t <= G.out_since ? G.kill_t : G.out_since;
                out_ms = (now_s() - from) * 1000.0;
                G.outage_ms = out_ms;
                G.restarts++;
                out_frames = G.unavail;
                G.out_since = 0;
                back = 1;
            }
        }
        G.jit[G.jit_n % LAT_RING] = late;
        G.jit_n++;
        if (late > G.jit_max) G.jit_max = late;
        G.lat_last = r.total_ns;
        if (rc == SCOREAI_EOK) G.perc_served_prio = r.served_prio;
        if (r.total_ns > G.lat_max) G.lat_max = r.total_ns;
        G.misses += (uint64_t)miss;
        G.sc.cls = cls;
        G.sc.raw = raw;
        G.sc.t = now_s();
        int dom_was = G.dom_out;
        G.dom_out = outside;
        G.dom_held = held;
        G.dom_frames += (unsigned)outside;
        G.dom_held_n += (unsigned)held;
        if (outside) aip_snprintf_detail(G.dom_detail, sizeof(G.dom_detail), r.monitor_detail);
        unsigned before = G.sc.collisions;
        step(&G.sc, cls, TICK_MS / 1000.0, &stopped_for, &clear_for, &calm_for, &rng);
        int crashed = G.sc.collisions != before;
        pthread_mutex_unlock(&G.mtx);
        if (crashed) event("breach", "COLLISION: the car did not stop in time");
        if (cls == 3 && last_cls != 3) event("fault", "perception: SENSOR_FAULT -> minimal-risk stop");
        if (outside && !dom_was)
            event("health", "perception outside its trained domain (%s): its CLEAR now needs the lane clear for %.0f m",
                  r.monitor_detail, LANE_RULE_M);
        else if (!outside && dom_was && rc == SCOREAI_EOK)
            event("info", "perception back inside its trained domain");
        if (back)
            event("info", "service back after %.0f ms: restarted by its supervisor, perception %s reloaded "
                  "from the verified store; %u frame%s ran the fail-safe", out_ms, G.ver_perc, out_frames,
                  out_frames == 1 ? "" : "s");
        last_cls = cls;
        demo_sleep_until(next);
    }
    atomic_store(&g_stop, 1);
    pthread_join(ui, NULL);
    if (kt_on) pthread_join(kt, NULL);
    pthread_join(plan, NULL);
    if (ops_on) pthread_join(ops, NULL);
    if (shw_on) pthread_join(shw, NULL);
    for (int i = 0; i < n_as; i++) pthread_join(as[i], NULL);
    drive_http_stop();

    pstats_t fs;
    pstats(&fs);
    scoreai_shadow_report_t sr;
    memset(&sr, 0, sizeof(sr));
    int spe = 0;
    if (g_shadow_on) {
        /* the latest report: now, or the one kept from before a crash ended the shadow */
        if (scoreai_pkg_shadow_report(c, "perception", &sr, &spe) != SCOREAI_EOK || !sr.frames) {
            pthread_mutex_lock(&G.mtx);
            if (g_shadow_have) sr = g_shadow_rep;
            pthread_mutex_unlock(&G.mtx);
        }
        if (sr.frames)
            printf("\nshadow: perception %s beside %s: %llu scans compared, %llu agree, %llu differ, %llu dropped, "
                   "p99 %.2f ms\n", sr.version, sr.against, (unsigned long long)sr.frames,
                   (unsigned long long)sr.agree, (unsigned long long)sr.differ, (unsigned long long)sr.dropped,
                   sr.p99_us / 1000.0);
        else
            printf("\nshadow: no report (the service restarted before the first one was kept)\n");
    }
    pthread_mutex_lock(&G.mtx);
    printf("\nRESULT tag=%s os=%s demo=drive seconds=%.1f perception_n=%llu p50_us=%.1f p99_us=%.1f max_us=%.1f "
           "misses=%llu jitter_p99_us=%.1f jitter_max_us=%.1f collisions=%u plans=%u full=%u partial=%u "
           "timeout=%u assistants=%d assistant_reqs=%u rt_prio=%d restarts=%u outage_ms=%.1f unavail=%u "
           "model_p50_us=%.1f ipc_p50_us=%.1f dom_frames=%u dom_held=%u",
           g_tag, G.os, G.sc.t, (unsigned long long)G.lat_n, (double)fs.p50 / 1e3, (double)fs.p99 / 1e3,
           (double)G.lat_max / 1e3, (unsigned long long)G.misses, (double)fs.jit_p99 / 1e3,
           (double)G.jit_max / 1e3, G.sc.collisions, G.plan_n, G.plan_full,
           G.plan_partial, G.plan_timeout, g_assistants, G.load_reqs, G.prio_ok, G.restarts, G.outage_ms,
           G.unavail, (double)fs.model_p50 / 1e3, (double)fs.ipc_p50 / 1e3, G.dom_frames, G.dom_held_n);
    if (g_shadow_on)
        printf(" shadow_n=%llu shadow_agree=%llu shadow_differ=%llu shadow_dropped=%llu shadow_p99_us=%u",
               (unsigned long long)sr.frames, (unsigned long long)sr.agree, (unsigned long long)sr.differ,
               (unsigned long long)sr.dropped, sr.p99_us);
    printf("\n");
    int ok = G.misses == 0 && G.sc.collisions == 0;
    pthread_mutex_unlock(&G.mtx);
    scoreai_unload(c, ps);
    scoreai_close(c);
    return ok ? 0 : 1;
}
