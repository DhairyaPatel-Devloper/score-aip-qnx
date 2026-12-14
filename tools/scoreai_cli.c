/*
 * scoreai_cli.c - "scoreai" command-line tool
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 *   scoreai status                         service status
 *   scoreai version                        library, protocol and service versions
 *   scoreai wait [-t s]                    block until the service answers (default 5 s)
 *   scoreai top [-i ms] [-n count]         live per-model metrics
 *   scoreai models                         loaded models, one line each
 *   scoreai pkg list                       packages in the store
 *   scoreai pkg register <dir>             S-CORE lifecycle calls (PR #19)
 *   scoreai pkg verify <name> <version>
 *   scoreai pkg activate <name> <version>
 *   scoreai pkg approve <name> <version>   record last-known-good approval
 *   scoreai pkg rollback <name>
 *   scoreai pkg remove <name> <version>    free space: not the active version or the rollback target
 *   scoreai pkg shadow <name> <version>    run a verified version beside the active one, never answering
 *   scoreai pkg shadow <name> [-]          what it agreed and differed on; - stops it
 *   scoreai pkg install <dir>              register + verify + approve + activate
 *   scoreai plan [-d ms] "<scene>"         ask the planner, with a deadline
 *   scoreai perceive [-d ms] [-s] [-m package] <obstacle_m> <speed_mps>
 *                                          run a perception model (default "perception")
 *   scoreai crash [-f]                     SIGKILL the service, as a crash would (a
 *                                          supervised one, score-aip -W, comes back)
 *   scoreai freeze [-f]                    SIGSTOP the service, as a hang would; the
 *                                          -W supervisor's heartbeat check restarts it
 *   scoreai blackbox                       the service's flight recorder: its last
 *                                          64 events, readable even after it died
 *   scoreai help                           every command (also -h, --help)
 */
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>

#include "aip_blackbox.h"
#include "scoreai.h"
#include "aip_proto.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const char *g_path = NULL;

static int die(const char *what, int rc)
{
    fprintf(stderr, "scoreai: %s: %s\n", what, scoreai_strerror(rc));
    return 1;
}

static scoreai_t open_or_die(void)
{
    scoreai_t c;
    int rc = scoreai_open(&c, g_path);
    if (rc) {
        fprintf(stderr, "scoreai: cannot reach the service: %s\n", scoreai_strerror(rc));
        exit(1);
    }
    return c;
}

static double ms(uint64_t ns) { return (double)ns / 1e6; }

/* The endpoint scoreai_open() uses for g_path, for messages. */
static const char *endpoint(void)
{
    const char *p = g_path;
#ifdef __QNXNTO__
    if (!p) p = getenv("SCOREAI_DEVICE");
    if (!p) p = "/dev/score/aip";
#else
    if (!p) p = getenv("SCOREAI_SOCKET");
    if (!p) p = "/tmp/scoreai.sock";
#endif
    return p;
}

static uint64_t mono_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

/* Block until a service answers (asked every 5 ms), for a script that has just started one in
 * the background: the counterpart of QNX's "waitfor /dev/score/aip", but it
 * waits for an answer, not only for the name to exist. */
static int cmd_wait(int argc, char **argv)
{
    int secs = 5, opt;
    optind = 1;
    while ((opt = getopt(argc, argv, "t:")) != -1)
        if (opt == 't') secs = atoi(optarg) > 0 ? atoi(optarg) : 1;
    uint64_t t0 = mono_ns(), limit = (uint64_t)secs * 1000000000u;
    for (;;) {
        scoreai_t c;
        int orc = scoreai_open(&c, g_path);
        if (orc == SCOREAI_EOK) {
            scoreai_status_t st;
            int rc = scoreai_status(c, &st);
            scoreai_close(c);
            if (rc == SCOREAI_EOK) {
                printf("score-aip %s is up (pid %d) after %.1f ms\n", st.version, (int)st.server_pid,
                       ms(mono_ns() - t0));
                return 0;
            }
        } else if (orc != SCOREAI_EUNAVAIL) {     /* it answered, but cannot be used: waiting won't help */
            fprintf(stderr, "scoreai: a service answered at %s but cannot be used: %s\n", endpoint(),
                    scoreai_strerror(orc));
            return 1;
        }
        if (mono_ns() - t0 >= limit) {
            fprintf(stderr, "scoreai: no service answered at %s within %d s\n", endpoint(), secs);
            return 1;
        }
        nanosleep(&(struct timespec){ .tv_nsec = 5 * 1000000 }, NULL);
    }
}

static int cmd_version(void)
{
    printf("scoreai %s (protocol %u)\n", scoreai_version(), AIP_PROTO_VERSION);
    scoreai_t c;
    int rc = scoreai_open(&c, g_path);
    if (rc == SCOREAI_EOK) {
        printf("service score-aip %s\n", scoreai_server_version(c));
        scoreai_close(c);
    } else {
        printf("service: %s\n", scoreai_strerror(rc));
    }
    return 0;
}

static int cmd_status(void)
{
    scoreai_t c = open_or_die();
    scoreai_status_t s;
    int rc = scoreai_status(c, &s);
    if (rc) return die("status", rc);
    printf("score-aip %s on %s, pid %d, protocol v%u, up %.1f s%s\n", s.version, s.os, s.server_pid,
           s.proto_version, (double)s.uptime_ns / 1e9, s.dev_mode ? ", developer mode" : "");
    printf("runtimes:     %s\n", s.backends);
    printf("QM workers:   %u, %s\n", s.qm_workers, s.qm_sched);
    printf("Access:       %s\n", s.access);
    printf("Safety lane:  %s\n", s.safety_gate);
    if (s.supervised)
        printf("Supervisor:   restarts the service at once if it dies, kills and restarts it if it hangs or "
               "never comes up, slows a crash storm (%u restart%s so far)\n", s.restarts, s.restarts == 1 ? "" : "s");
    if (s.abilities_locked)
        printf("Lockdown:     %u abilities denied and locked after start-up\n", s.abilities_locked);
    else
        printf("Lockdown:     none (QNX procmgr abilities; not on this OS or refused)\n");
    printf("models %u, sessions %u, connections %u, QM queue %u\n", s.models_loaded,
           s.sessions, s.connections, s.qm_queue_depth);
    printf("requests %llu: ok %llu, partial %llu, timeout %llu, cancelled %llu, denied %llu, errors %llu\n",
           (unsigned long long)s.invokes, (unsigned long long)s.ok, (unsigned long long)s.partials,
           (unsigned long long)s.timeouts, (unsigned long long)s.cancels,
           (unsigned long long)s.denials, (unsigned long long)s.errors);
    if (s.last_crash[0]) printf("Last crash:   %s\n", s.last_crash);
    scoreai_close(c);
    return 0;
}

static void print_models(scoreai_t c, int header)
{
    uint32_t n = 0;
    scoreai_model_stats_t st;
    if (header)
        printf("%-14s %-10s %-22s %-6s %4s %8s %7s %7s %7s %9s %9s %9s %8s %5s %5s\n", "MODEL", "VERSION",
               "RUNTIME", "DOMAIN", "SESS", "REQS", "PARTIAL", "TIMEOUT", "CANCEL", "P50 ms",
               "P99 ms", "MAX ms", "CPU s", "PRIO", "FROM");
    for (uint32_t i = 0; scoreai_model_stats(c, i, &st, &n) == SCOREAI_EOK && i < n; i++) {
        char pr[12] = "-", fr[12] = "-";
        if (st.last_prio >= 0) {
            snprintf(pr, sizeof(pr), "%d", st.last_prio);
            snprintf(fr, sizeof(fr), "%d", st.last_client_prio);
        }
        printf("%-14s %-10s %-22s %-6s %4u %8llu %7llu %7llu %7llu %9.3f %9.3f %9.3f %8.2f %5s %5s\n", st.name,
               st.version, st.runtime, st.domain == SCOREAI_DOMAIN_SAFETY ? "safety" : "qm",
               st.sessions, (unsigned long long)st.invokes, (unsigned long long)st.partials,
               (unsigned long long)st.timeouts, (unsigned long long)st.cancels, ms(st.p50_ns),
               ms(st.p99_ns), ms(st.max_ns), (double)st.cpu_ns / 1e9, pr, fr);
        if (st.monitored)
            printf("  domain monitor (%s): checked %llu, outside bounds %llu, novel %llu, refused %llu%s%s\n",
                   st.mon_enforce ? "enforced" : "flags", (unsigned long long)st.mon_checked,
                   (unsigned long long)st.mon_bounds, (unsigned long long)st.mon_novel,
                   (unsigned long long)st.mon_refused, st.mon_last[0] ? "; latest: " : "", st.mon_last);
    }
    if (n == 0) printf("(no models loaded)\n");
}

static int cmd_top(int argc, char **argv)
{
    int interval = 500, count = 0, opt;
    optind = 1;
    while ((opt = getopt(argc, argv, "i:n:")) != -1) {
        if (opt == 'i') interval = atoi(optarg);
        else if (opt == 'n') count = atoi(optarg);
    }
    scoreai_t c = open_or_die();
    for (int it = 0; count == 0 || it < count; it++) {
        scoreai_status_t s;
        if (scoreai_status(c, &s)) break;
        printf("\033[H\033[2J");
        printf("score-aip top  (%s, pid %d, up %.0f s)   QM: %u worker(s), queue %u, %s\n\n", s.os,
               s.server_pid, (double)s.uptime_ns / 1e9, s.qm_workers, s.qm_queue_depth, s.qm_sched);
        print_models(c, 1);
        printf("\nrequests %llu  ok %llu  partial %llu  timeout %llu  cancelled %llu  denied %llu  errors %llu\n",
               (unsigned long long)s.invokes, (unsigned long long)s.ok,
               (unsigned long long)s.partials, (unsigned long long)s.timeouts,
               (unsigned long long)s.cancels, (unsigned long long)s.denials,
               (unsigned long long)s.errors);
        fflush(stdout);
        struct timespec ts = { interval / 1000, (long)(interval % 1000) * 1000000L };
        nanosleep(&ts, NULL);
    }
    scoreai_close(c);
    return 0;
}

/* The last step of a pkg command: print the result with the service's
 * detail (e.g. the timing admission at activation), close the connection,
 * return the exit status. */
static void print_shadow(const char *name, const scoreai_shadow_report_t *r)
{
    static const char *perc[] = { "CLEAR", "CAUTION", "BRAKE", "SENSOR_FAULT" };
    int named = r->classes == 4 && strstr(name, "perception");   /* the 4-class networks of this repo */
    double pct = r->frames ? 100.0 * (double)r->agree / (double)r->frames : 0.0;
    printf("shadow %s %s beside %s, %s\n", name, r->version, r->against, r->watching ? "watching" : "stopped");
    printf("  compared %llu frames: %llu agree (%.1f%%), %llu differ; %llu dropped, %llu not finished, %u queued\n",
           (unsigned long long)r->frames, (unsigned long long)r->agree, pct, (unsigned long long)r->differ,
           (unsigned long long)r->dropped, (unsigned long long)r->errors, r->queued);
    printf("  the shadow's run time: p99 %.2f ms", r->p99_us / 1000.0);
    if (r->classes) printf("; largest score difference %.3g", (double)r->max_diff);
    printf("\n");
    if (!r->classes) {
        printf("  outputs compared byte for byte\n");
        return;
    }
    printf("  rows: %s's answer; columns: %s's\n", r->against, r->version);
    printf("  %-14s", "");
    for (uint32_t k = 0; k < r->classes; k++) {
        if (named) printf(" %13s", perc[k]);
        else printf("      class %u", k);
    }
    printf("\n");
    for (uint32_t i = 0; i < r->classes; i++) {
        if (named) printf("  %-14s", perc[i]);
        else printf("  class %-8u", i);
        for (uint32_t k = 0; k < r->classes; k++) printf(" %13u", r->matrix[i][k]);
        printf("\n");
    }
}

static int pkg_result(scoreai_t c, const char *what, int rc, int pe)
{
    const char *d = scoreai_pkg_detail(c);
    int ret;
    if (rc == SCOREAI_EOK) {
        printf("%s: OK%s%s\n", what, *d ? ", " : "", d);
        ret = 0;
    } else if (rc == SCOREAI_EVERIFY) {
        printf("%s: %s%s%s%s\n", what, scoreai_pkg_strerror(pe), *d ? " (" : "", d, *d ? ")" : "");
        ret = 3;
    } else {
        ret = die(what, rc);
    }
    scoreai_close(c);
    return ret;
}

static int cmd_pkg(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "scoreai pkg list|register|verify|activate|approve|rollback|remove|install|shadow\n"); return 2; }
    scoreai_t c = open_or_die();
    const char *op = argv[1];
    int pe = 0, rc = 0;
    char name[64] = "", ver[32] = "";
    if (!strcmp(op, "list")) {
        uint32_t n = 0;
        scoreai_pkg_info_t p;
        printf("%-14s %-12s %-11s %-4s %-24s %s\n", "NAME", "VERSION", "STATE", "LKG", "RUNTIME", "KEY");
        for (uint32_t i = 0; scoreai_pkg_list(c, i, &p, &n) == SCOREAI_EOK && i < n; i++)
            printf("%-14s %-12s %-11s %-4s %-24s %s\n", p.name, p.version,
                   scoreai_pkg_state_name(p.state), p.lkg ? "yes" : "", p.runtime, p.key_id);
        if (n == 0) printf("(store is empty)\n");
    } else if (!strcmp(op, "register") && argc >= 3) {
        rc = scoreai_pkg_register(c, argv[2], name, sizeof(name), ver, sizeof(ver), &pe);
        if (rc == SCOREAI_EOK) printf("registered %s %s\n", name, ver);
        else return pkg_result(c, "register", rc, pe);
    } else if (!strcmp(op, "verify") && argc >= 4) {
        rc = scoreai_pkg_verify(c, argv[2], argv[3], &pe);      /* before reading pe */
        return pkg_result(c, "verify", rc, pe);
    } else if (!strcmp(op, "activate") && argc >= 4) {
        rc = scoreai_pkg_activate(c, argv[2], argv[3], &pe);
        return pkg_result(c, "activate", rc, pe);
    } else if (!strcmp(op, "approve") && argc >= 4) {
        rc = scoreai_pkg_approve(c, argv[2], argv[3], &pe);
        return pkg_result(c, "approve", rc, pe);
    } else if (!strcmp(op, "remove") && argc >= 4) {
        rc = scoreai_pkg_remove(c, argv[2], argv[3], &pe);
        if (rc == SCOREAI_ENOSYS) {
            printf("remove: the service is %s; removing versions needs 0.6.10 or later\n",
                   scoreai_server_version(c));
            scoreai_close(c);
            return 3;
        }
        return pkg_result(c, "remove", rc, pe);
    } else if (!strcmp(op, "shadow") && argc >= 3) {
        if (argc >= 4) rc = scoreai_pkg_shadow(c, argv[2], argv[3], &pe);
        scoreai_shadow_report_t r;
        if (argc < 4) rc = scoreai_pkg_shadow_report(c, argv[2], &r, &pe);
        if (rc == SCOREAI_ENOSYS) {
            printf("shadow: the service is %s; shadow mode needs 0.6.18 or later\n", scoreai_server_version(c));
            scoreai_close(c);
            return 3;
        }
        if (argc >= 4 || rc != SCOREAI_EOK) return pkg_result(c, "shadow", rc, pe);
        print_shadow(argv[2], &r);
    } else if (!strcmp(op, "rollback") && argc >= 3) {
        rc = scoreai_pkg_rollback(c, argv[2], ver, sizeof(ver), &pe);
        if (rc == SCOREAI_EOK) printf("rolled back %s to %s\n", argv[2], ver);
        else return pkg_result(c, "rollback", rc, pe);
    } else if (!strcmp(op, "install") && argc >= 3) {
        rc = scoreai_pkg_register(c, argv[2], name, sizeof(name), ver, sizeof(ver), &pe);
        if (rc) return pkg_result(c, "register", rc, pe);
        if ((rc = scoreai_pkg_verify(c, name, ver, &pe))) return pkg_result(c, "verify", rc, pe);
        /* activate before approving: a version refused at activation (timing
         * admission) must not become a known-good one */
        if ((rc = scoreai_pkg_activate(c, name, ver, &pe))) return pkg_result(c, "activate", rc, pe);
        char adm[112];
        snprintf(adm, sizeof(adm), "%s", scoreai_pkg_detail(c));
        if ((rc = scoreai_pkg_approve(c, name, ver, &pe))) return pkg_result(c, "approve", rc, pe);
        printf("installed %s %s (registered, verified, approved, active)\n", name, ver);
        if (adm[0]) printf("timing admission: %s\n", adm);
    } else {
        fprintf(stderr, "scoreai pkg: bad arguments\n");
        scoreai_close(c);
        return 2;
    }
    scoreai_close(c);
    return 0;
}

static int cmd_plan(int argc, char **argv)
{
    int deadline_ms = 0, opt;
    optind = 1;
    while ((opt = getopt(argc, argv, "d:")) != -1) if (opt == 'd') deadline_ms = atoi(optarg);
    if (optind >= argc) { fprintf(stderr, "scoreai plan [-d ms] \"SCENE pedestrian 18m ego 42kmh wet\"\n"); return 2; }
    char prompt[256];
    snprintf(prompt, sizeof(prompt), "%s\n", argv[optind]);
    scoreai_t c = open_or_die();
    scoreai_session_t s;
    scoreai_model_info_t info;
    int pe = 0, rc = scoreai_load(c, "planner", "^1.0.0", &s, &info, &pe);
    if (rc) { if (rc == SCOREAI_EVERIFY) fprintf(stderr, "load planner: %s\n", scoreai_pkg_strerror(pe)); return die("load planner", rc); }
    char out[512];
    scoreai_request_t rq = { .input = prompt, .input_size = strlen(prompt), .output = out,
                             .output_capacity = sizeof(out) - 1,
                             .deadline_ns = deadline_ms ? scoreai_deadline_from_ms((uint32_t)deadline_ms) : 0,
                             .flags = SCOREAI_F_PARTIAL_OK };
    scoreai_result_t r;
    rc = scoreai_invoke(c, s, &rq, &r);
    out[r.output_size] = '\0';
    printf("planner %s (%s): %s, %u tokens, %.2f ms in runtime (%.2f ms CPU, priority %d), %.2f ms queued, "
           "%.2f ms total\n", info.version, info.runtime, scoreai_strerror(rc), r.progress, ms(r.latency_ns),
           ms(r.cpu_ns), r.served_prio, ms(r.queue_ns), ms(r.total_ns));
    if (r.output_size)                   /* the text so far; a partial plan ends without a newline */
        printf("%s%s", out, out[r.output_size - 1] == '\n' ? "" : " ...\n");
    scoreai_close(c);
    return rc == SCOREAI_EOK || rc == SCOREAI_EPARTIAL ? 0 : 1;
}

/* Synthetic forward scan with one stationary obstacle in the ego lane, using
 * the same geometry as tools/train/perception_data.py (64 beams, +-30 deg). */
static void make_scan(float *x, double obstacle_m, double speed)
{
    for (int i = 0; i < 64; i++) {
        double a = (-30.0 + 60.0 * i / 63.0) * M_PI / 180.0;
        double c = cos(a), s = sin(a), r = 0.0;
        double edge = s > 0 ? 6.0 / s : (s < 0 ? -6.0 / s : 1e9);
        r = edge;
        if (obstacle_m > 0 && c > 1e-6) {
            double t = obstacle_m / c, y = t * s;
            if (fabs(y) <= 0.95 && t < r) r = t;
        }
        x[i] = (float)(r > 100.0 ? 0.0 : r);
    }
    x[64] = (float)speed;
}

static int perceive_usage(void)
{
    fprintf(stderr, "scoreai perceive [-d ms] [-s] [-m package] <obstacle_m|0> <speed_mps>\n"
                    "  -m  the package to run (default perception): any model that reads the\n"
                    "      65-number scan and returns the four scores\n"
                    "  -s  refuse an input outside the model's trained domain\n");
    return 2;
}

static int cmd_perceive(int argc, char **argv)
{
    static const char *cls[] = { "CLEAR", "CAUTION", "BRAKE", "SENSOR_FAULT" };
    const char *model = "perception";
    int deadline_ms = 0, strict = 0, opt;
    optind = 1;
    while ((opt = getopt(argc, argv, "d:m:s")) != -1) {
        if (opt == 'd') deadline_ms = atoi(optarg);
        else if (opt == 'm') model = optarg;
        else if (opt == 's') strict = 1;
        else return perceive_usage();          /* never run with shifted arguments */
    }
    if (optind + 1 >= argc) return perceive_usage();
    float in[65], out[4] = { 0 };
    make_scan(in, atof(argv[optind]), atof(argv[optind + 1]));
    scoreai_t c = open_or_die();
    scoreai_session_t s;
    scoreai_model_info_t info;
    int pe = 0, rc = scoreai_load(c, model, "^1.0.0", &s, &info, &pe);
    if (rc) {
        if (rc == SCOREAI_EVERIFY)
            fprintf(stderr, "scoreai: load %s: %s (%s)\n", model, scoreai_strerror(rc), scoreai_pkg_strerror(pe));
        else
            fprintf(stderr, "scoreai: load %s: %s\n", model, scoreai_strerror(rc));
        scoreai_close(c);
        return 1;
    }
    scoreai_request_t rq = { .input = in, .input_size = sizeof(in), .output = out,
                             .output_capacity = sizeof(out),
                             .deadline_ns = deadline_ms ? scoreai_deadline_from_ms((uint32_t)deadline_ms) : 0,
                             .flags = strict ? SCOREAI_F_IN_DOMAIN : 0 };
    scoreai_result_t r;
    rc = scoreai_invoke(c, s, &rq, &r);
    if (rc == SCOREAI_EDOMAIN) {
        printf("%s %s: refused, %s: %s\n", model, info.version, scoreai_strerror(rc), r.monitor_detail);
        scoreai_close(c);
        return 3;
    }
    if (rc) return die("invoke", rc);
    if (r.output_size < sizeof(out)) {
        fprintf(stderr, "%s returned %zu bytes, expected %zu (the four scores)\n", model, r.output_size, sizeof(out));
        scoreai_close(c);
        return 1;
    }
    int best = 0;
    for (int i = 1; i < 4; i++) if (out[i] > out[best]) best = i;
    printf("%s %s: %s  (scores %.2f %.2f %.2f %.2f)  %.3f ms in runtime, %.3f ms total\n",
           model, info.version, cls[best], out[0], out[1], out[2], out[3], ms(r.latency_ns), ms(r.total_ns));
    if (r.monitor & SCOREAI_MON_CHECKED) {
        if (r.monitor & (SCOREAI_MON_BOUNDS | SCOREAI_MON_NOVEL))
            printf("  domain monitor: OUTSIDE what the model was trained on: %s\n", r.monitor_detail);
        else
            printf("  domain monitor: inside what the model was trained on (novelty %.2f)\n", (double)r.novelty);
    }
    scoreai_close(c);
    return 0;
}

/* Simulate a crash: SIGKILL the service process. Refused for an unsupervised
 * service unless -f, because nothing would bring it back. */
static int cmd_crash(int argc, char **argv)
{
    int force = argc > 1 && !strcmp(argv[1], "-f");
    scoreai_t c = open_or_die();
    scoreai_status_t s;
    int rc = scoreai_status(c, &s);
    scoreai_close(c);
    if (rc) return die("status", rc);
    if (!s.supervised && !force) {
        fprintf(stderr, "score-aip (pid %d) is not supervised, so nothing would restart it; "
                        "start it with -W, or use crash -f\n", s.server_pid);
        return 1;
    }
    if (kill((pid_t)s.server_pid, SIGKILL) != 0) { perror("kill"); return 1; }
    printf("killed score-aip pid %d with SIGKILL%s\n", s.server_pid,
           s.supervised ? "; its supervisor starts a new one and clients reconnect on their next call" : "");
    return 0;
}

/* Simulate a hang: SIGSTOP the service. It does not die, so only alive
 * supervision (the -W supervisor's heartbeat check) can bring it back.
 * Refused for an unsupervised service unless -f; `kill -CONT <pid>` wakes it. */
static int cmd_freeze(int argc, char **argv)
{
    int force = argc > 1 && !strcmp(argv[1], "-f");
    scoreai_t c = open_or_die();
    scoreai_status_t s;
    int rc = scoreai_status(c, &s);
    scoreai_close(c);
    if (rc) return die("status", rc);
    if (!s.supervised && !force) {
        fprintf(stderr, "score-aip (pid %d) is not supervised, so nothing would notice the hang; "
                        "start it with -W, or use freeze -f (then kill -CONT %d)\n", s.server_pid, s.server_pid);
        return 1;
    }
    if (kill((pid_t)s.server_pid, SIGSTOP) != 0) { perror("kill"); return 1; }
    if (s.supervised)
        printf("froze score-aip pid %d with SIGSTOP; its supervisor sees the heartbeat stop, kills it "
               "and starts a new one (hang limit: SCOREAI_HANG_MS, default 500 ms)\n", s.server_pid);
    else
        printf("froze score-aip pid %d with SIGSTOP; nothing supervises it: kill -CONT %d\n",
               s.server_pid, s.server_pid);
    return 0;
}

static const char *bb_event(uint32_t e)
{
    static const char *const n[] = { "?", "start", "end", "load", "unload", "denied", "domain" };
    return e < sizeof(n) / sizeof(n[0]) ? n[e] : "?";
}

/* Read the flight recorder straight from shared memory: works while the
 * service runs, and after it died, until the next instance starts. */
static int cmd_blackbox(void)
{
    const char *ep = g_path;
#ifdef __QNX__
    if (!ep) ep = "/dev/score/aip";
#else
    if (!ep) ep = getenv("SCOREAI_SOCKET") ? getenv("SCOREAI_SOCKET") : "/tmp/scoreai.sock";
#endif
    char name[128];
    aip_bb_name(ep, name, sizeof(name));
    int fd = shm_open(name, O_RDONLY, 0);
    if (fd < 0) { fprintf(stderr, "scoreai: no black box for %s (%s)\n", ep, name); return 1; }
    void *p = mmap(NULL, sizeof(aip_bb_t), PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (p == MAP_FAILED) { perror("scoreai: mmap"); return 1; }
    const aip_bb_t *bb = p;
    if (bb->magic != AIP_BB_MAGIC || bb->layout != AIP_BB_LAYOUT) {
        fprintf(stderr, "scoreai: %s is not a black box this version can read\n", name);
        return 1;
    }
    static aip_bb_entry_t ev[AIP_BB_SLOTS];
    size_t n = aip_bb_snapshot(bb, ev, AIP_BB_SLOTS);
    int alive = bb->pid > 0 && kill(bb->pid, 0) == 0;
    char ver[sizeof(bb->version) + 1];
    memcpy(ver, bb->version, sizeof(bb->version));
    ver[sizeof(bb->version)] = '\0';
    printf("black box %s: score-aip %s, pid %d, %s\n", name, ver, (int)bb->pid,
           alive ? "running" : bb->clean_exit ? "stopped cleanly" : "DIED (the next start writes a post-mortem)");
    uint64_t end = n ? ev[n - 1].t_ns : 0;
    printf("%10s  %-6s  %-16s  %-7s  %-7s  %-6s  %s\n", "ms", "EVENT", "MODEL", "PID", "SESSION", "DOMAIN", "DETAIL");
    for (size_t i = 0; i < n; i++) {
        char m[sizeof(ev[i].model) + 1];
        memcpy(m, ev[i].model, sizeof(ev[i].model));
        m[sizeof(ev[i].model)] = '\0';
        char d[96] = "";
        if (ev[i].event == AIP_BB_START) snprintf(d, sizeof(d), "prio %d", (int)ev[i].prio);
        else if (ev[i].event == AIP_BB_DOMAIN) aip_bb_domain_desc(&ev[i], d, sizeof(d));
        else if (ev[i].event == AIP_BB_END) snprintf(d, sizeof(d), "%s, %u us", scoreai_strerror(ev[i].status), ev[i].dur_us);
        else if (ev[i].event != AIP_BB_UNLOAD) snprintf(d, sizeof(d), "%s", scoreai_strerror(ev[i].status));
        printf("%10.3f  %-6s  %-16s  %-7d  %-7u  %-6s  %s\n", -(double)(end - ev[i].t_ns) / 1e6,
               bb_event(ev[i].event), m, (int)ev[i].client_pid, ev[i].session,
               ev[i].domain == SCOREAI_DOMAIN_SAFETY ? "safety" : ev[i].domain ? "qm" : "-", d);
    }
    if (!n) printf("(no events yet)\n");
    munmap(p, sizeof(aip_bb_t));
    return 0;
}

static int cmd_help(void)
{
    printf("scoreai: talk to score-aip, the AI platform service\n"
           "\n"
           "usage: scoreai [-p path] <command> [options]\n"
           "  -p path   the service (QNX: $SCOREAI_DEVICE or /dev/score/aip;\n"
           "            Linux: $SCOREAI_SOCKET or /tmp/scoreai.sock)\n"
           "\n"
           "commands:\n"
           "  status                          version, uptime, access rules, requests, last crash\n"
           "  wait [-t s]                     block until the service answers (default 5 s)\n"
           "  top [-i ms] [-n count]          live per-model metrics\n"
           "  models                          loaded models, one line each, with monitor counts\n"
           "  pkg list | install <dir> | register <dir> | verify|activate|approve|remove <name> <version>\n"
           "      | rollback <name>           packages and the S-CORE lifecycle\n"
           "  pkg shadow <name> <version>     run a verified version beside the active one, never\n"
           "                                  answering; pkg shadow <name>: what they agreed on;\n"
           "                                  pkg shadow <name> -: stop it\n"
           "  plan [-d ms] \"<scene>\"          ask the planner (an LLM), with a deadline\n"
           "  perceive [-d ms] [-s] [-m package] <obstacle_m> <speed_mps>\n"
           "                                  run a perception model; -s refuses an input\n"
           "                                  outside what it was trained on\n"
           "  crash [-f]                      SIGKILL the service, as a crash would\n"
           "  freeze [-f]                     SIGSTOP the service, as a hang would\n"
           "  blackbox                        the flight recorder: the service's last 64 events\n"
           "  version                         library, protocol and service versions\n"
           "  help                            this text (also -h, --help)\n");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "-p")) { g_path = argv[2]; argc -= 2; argv += 2; }
    if (argc < 2) {
        fprintf(stderr, "usage: scoreai [-p path] status|wait|top|models|pkg|plan|perceive|crash|freeze|blackbox|version|help ...\n");
        return 2;
    }
    const char *cmd = argv[1];
    if (!strcmp(cmd, "help") || !strcmp(cmd, "--help") || !strcmp(cmd, "-h")) return cmd_help();
    if (!strcmp(cmd, "version") || !strcmp(cmd, "--version")) return cmd_version();
    if (!strcmp(cmd, "status")) return cmd_status();
    if (!strcmp(cmd, "wait")) return cmd_wait(argc - 1, argv + 1);
    if (!strcmp(cmd, "top")) return cmd_top(argc - 1, argv + 1);
    if (!strcmp(cmd, "models")) { scoreai_t c = open_or_die(); print_models(c, 1); scoreai_close(c); return 0; }
    if (!strcmp(cmd, "pkg")) return cmd_pkg(argc - 1, argv + 1);
    if (!strcmp(cmd, "plan")) return cmd_plan(argc - 1, argv + 1);
    if (!strcmp(cmd, "perceive")) return cmd_perceive(argc - 1, argv + 1);
    if (!strcmp(cmd, "crash")) return cmd_crash(argc - 1, argv + 1);
    if (!strcmp(cmd, "freeze")) return cmd_freeze(argc - 1, argv + 1);
    if (!strcmp(cmd, "blackbox")) return cmd_blackbox();
    fprintf(stderr, "scoreai: unknown command %s\n", cmd);
    return 2;
}
