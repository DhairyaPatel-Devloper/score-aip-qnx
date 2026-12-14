/*
 * demo_fuzz.c - the service survives hostile clients
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Sends thousands of malformed requests (random commands, sizes and bytes
 * through the raw transport, and random arguments through the API), then
 * hostile inputs to a real model through a real session (so the
 * operating-domain monitor and the model see them), and checks that the
 * service still answers and that nothing leaked.
 */
#include "demo_common.h"

#include "aip_proto.h"

#ifdef __QNX__
#include <devctl.h>
#include <fcntl.h>
#else
#include <sys/socket.h>
#include <sys/un.h>
#endif

static unsigned rnd(void) { return (unsigned)rand(); }

/* Hostile inputs to perception, if it is installed, through a real session:
 * random 32-bit patterns (NaN, infinities, denormals, huge values), one
 * planted special value most of the time, now and then a wrong size, and
 * the in-domain-only flag half the time. Every reply must be a defined
 * outcome: answered, refused as outside the domain, rejected as invalid
 * input, or timed out. Returns -1 if perception is not installed, else the
 * number of replies that were none of these. */
static int model_fuzz(scoreai_t c, int rounds, int counts[4])
{
    scoreai_session_t s;
    scoreai_model_info_t info;
    int pe = 0;
    if (scoreai_load(c, "perception", "^1.0.0", &s, &info, &pe) != SCOREAI_EOK) return -1;
    static const uint32_t special[] = { 0x7fc00000u, 0x7f800000u, 0xff800000u, 0x00000001u, 0x7f7fffffu, 0x80000000u };
    int odd = 0;
    for (int i = 0; i < rounds; i++) {
        uint32_t in[66];
        float out[4];
        for (int j = 0; j < 66; j++) in[j] = ((uint32_t)rnd() << 16) ^ (uint32_t)rnd();
        if (rnd() % 4) in[rnd() % 65] = special[rnd() % 6];
        size_t size = rnd() % 8 == 0 ? rnd() % sizeof(in) : 65 * sizeof(float);
        scoreai_request_t rq = { .input = in, .input_size = size, .output = out,
                                 .output_capacity = sizeof(out),
                                 .deadline_ns = scoreai_deadline_from_ms(50),
                                 .flags = rnd() % 2 ? SCOREAI_F_IN_DOMAIN : 0 };
        scoreai_result_t r;
        switch (scoreai_invoke(c, s, &rq, &r)) {
        case SCOREAI_EOK:      counts[0]++; break;
        case SCOREAI_EDOMAIN:  counts[1]++; break;
        case SCOREAI_EINVAL:   counts[2]++; break;
        case SCOREAI_ETIMEOUT: counts[3]++; break;
        default:               odd++; break;
        }
    }
    scoreai_unload(c, s);
    return odd;
}

static int raw_fuzz(int rounds)
{
    int sent = 0;
#ifdef __QNX__
    const char *path = getenv("SCOREAI_DEVICE") ? getenv("SCOREAI_DEVICE") : "/dev/score/aip";
    int fd = open(path, O_RDWR);
    if (fd < 0) return -1;
    static uint8_t buf[AIP_INLINE_MAX + 512];
    for (int i = 0; i < rounds; i++) {
        size_t n = rnd() % sizeof(buf);
        for (size_t j = 0; j < n; j++) buf[j] = (uint8_t)rnd();
        int cmds[] = { AIP_CMD_STATUS, AIP_CMD_LOAD, AIP_CMD_UNLOAD, AIP_CMD_INVOKE, AIP_CMD_CANCEL,
                       AIP_CMD_MODEL_STATS, AIP_CMD_PKG, AIP_CMD_PKG_LIST, (int)rnd() };
        int dcmd = cmds[rnd() % 9];
        if (rnd() % 3 == 0 && n >= sizeof(aip_msg_invoke_t)) {
            /* plausible invoke header that lies about its sizes or handle */
            aip_msg_invoke_t h;
            memcpy(&h, buf, sizeof(h));
            h.input_len = rnd() % 4 ? rnd() % (AIP_INLINE_MAX * 2) : rnd();
            h.output_cap = rnd();
            h.flags = rnd() % 4;                 /* sometimes AIP_INV_INPUT_SHM */
            h.deadline_ns = rnd() % 2 ? 0 : scoreai_deadline_from_ms(rnd() % 3);
            memcpy(buf, &h, sizeof(h));
            dcmd = AIP_CMD_INVOKE;
        }
        devctl(fd, dcmd, buf, n, NULL);
        sent++;
        if (rnd() % 64 == 0) {                   /* churn open files (OCBs) too */
            close(fd);
            if ((fd = open(path, O_RDWR)) < 0) return -1;
        }
    }
    close(fd);
#else
    const char *path = getenv("SCOREAI_SOCKET") ? getenv("SCOREAI_SOCKET") : "/tmp/scoreai.sock";
    static uint8_t buf[AIP_FRAME_MAX + 64];
    for (int i = 0; i < rounds; i++) {
        int fd = socket(AF_UNIX, SOCK_SEQPACKET, 0);
        struct sockaddr_un a = { .sun_family = AF_UNIX };
        snprintf(a.sun_path, sizeof(a.sun_path), "%s", path);
        if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) { close(fd); return -1; }
        for (int k = 0; k < 8; k++) {
            size_t n = rnd() % (sizeof(buf) - 1) + 1;
            for (size_t j = 0; j < n; j++) buf[j] = (uint8_t)rnd();
            if (n >= sizeof(aip_frame_t) && rnd() % 2) {          /* plausible header, bad body */
                aip_frame_t f = { 0x90 + rnd() % 9, rnd(), (uint32_t)(n - sizeof(aip_frame_t)), 0 };
                memcpy(buf, &f, sizeof(f));
            }
            if (send(fd, buf, n, MSG_NOSIGNAL) < 0) break;
            sent++;
        }
        close(fd);
    }
#endif
    return sent;
}

int main(int argc, char **argv)
{
    int rounds = argc > 1 ? atoi(argv[1]) : 2000;
    srand(2026);
    scoreai_t c = demo_open();
    scoreai_status_t before, after;
    scoreai_status(c, &before);

    int sent = raw_fuzz(rounds);
    DEMO_EXPECT(sent > 0, "sent %d malformed raw messages", sent);

    int api_calls = 0;
    for (int i = 0; i < rounds; i++) {
        char name[80], blob[300];
        for (size_t j = 0; j < sizeof(name) - 1; j++) name[j] = (char)(32 + rnd() % 95);
        name[rnd() % sizeof(name)] = '\0';
        name[sizeof(name) - 1] = '\0';
        for (size_t j = 0; j < sizeof(blob); j++) blob[j] = (char)rnd();
        scoreai_session_t s = rnd();
        int pe;
        switch (rnd() % 6) {
        case 0: scoreai_load(c, name, name, &s, NULL, &pe); break;
        case 1: scoreai_unload(c, rnd()); break;
        case 2: {
            char out[64];
            scoreai_request_t rq = { .input = blob, .input_size = rnd() % sizeof(blob), .output = out,
                                     .output_capacity = sizeof(out),
                                     .deadline_ns = scoreai_deadline_from_ms(rnd() % 5) };
            scoreai_result_t r;
            scoreai_invoke(c, rnd(), &rq, &r);
            break;
        }
        case 3: scoreai_pkg_verify(c, name, name, &pe); break;
        case 4: scoreai_pkg_register(c, name, NULL, 0, NULL, 0, &pe); break;
        default: scoreai_cancel(c, rnd()); break;
        }
        api_calls++;
    }
    DEMO_EXPECT(api_calls == rounds, "made %d random API calls", api_calls);

    int counts[4] = { 0, 0, 0, 0 };
    int odd = model_fuzz(c, rounds, counts);
    if (odd < 0) {
        printf("  (perception is not installed: hostile inputs to a real model skipped)\n");
    } else {
        DEMO_EXPECT(odd == 0, "%d hostile inputs to perception: %d answered, %d refused outside its domain, "
                    "%d rejected as invalid, %d timed out, %d other", rounds, counts[0], counts[1], counts[2],
                    counts[3], odd);
        DEMO_EXPECT(counts[1] > 0 && counts[2] > 0, "the domain monitor refused some and the model rejected "
                    "the wrong sizes");
    }

    int rc = scoreai_status(c, &after);
    DEMO_EXPECT(rc == SCOREAI_EOK, "service still answers");
    DEMO_EXPECT(after.sessions == before.sessions, "no leaked sessions (%u)", after.sessions);
    DEMO_EXPECT(after.connections <= before.connections + 1, "no leaked connections (%u)", after.connections);
    scoreai_close(c);
    return demo_done("demo_fuzz");
}
