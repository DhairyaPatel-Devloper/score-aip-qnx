/*
 * demo_shm.c - large inputs through shared memory instead of the message
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * QNX:   the client fills an anonymous shared-memory object (SHM_ANON) and,
 *        per request, makes a single-use, read-only handle for the service's
 *        PID with shm_create_handle(). The service opens it with
 *        shm_open_handle(); no buffer has a public name.
 * Linux: a memfd sealed against writes and resizing is passed with
 *        SCM_RIGHTS; the service refuses a buffer that is not sealed.
 */
#include "demo_common.h"

int main(void)
{
    scoreai_t c = demo_open();
    scoreai_status_t st;
    scoreai_status(c, &st);
    scoreai_session_t s;
    scoreai_model_info_t info;
    if (demo_load(c, "perception", NULL, NULL, 0, &s, &info) != SCOREAI_EOK) return 2;

    scoreai_buf_t buf;
    int rc = scoreai_buf_alloc(c, 4096, &buf);
    DEMO_EXPECT(rc == SCOREAI_EOK, "allocated a 4 KiB shared buffer");
    if (rc) return demo_done("demo_shm");
    demo_scan((float *)buf.base, 9.0, 22.0);

    float out[4];
    scoreai_request_t rq = { .input_buf = &buf, .input_size = 65 * sizeof(float), .output = out,
                             .output_capacity = sizeof(out), .deadline_ns = scoreai_deadline_from_ms(20) };
    scoreai_result_t r;
    if (!strcmp(st.os, "linux")) {
        rc = scoreai_invoke(c, s, &rq, &r);
        DEMO_EXPECT(rc == SCOREAI_EINVAL, "unsealed buffer refused: %s", scoreai_strerror(rc));
    }
    rc = scoreai_buf_seal(c, &buf);
    DEMO_EXPECT(rc == SCOREAI_EOK || strcmp(st.os, "linux"), "sealed the buffer (%s)",
                buf.sealed ? "contents and size can no longer change" : "best effort on this OS");
    rq.deadline_ns = scoreai_deadline_from_ms(20);
    rc = scoreai_invoke(c, s, &rq, &r);
    DEMO_EXPECT(rc == SCOREAI_EOK && demo_argmax4(out) == 2,
                "inference read the input from shared memory: %s, class %s, %.3f ms",
                scoreai_strerror(rc), rc == SCOREAI_EOK ? demo_classes[demo_argmax4(out)] : "-",
                demo_ms(r.total_ns));
    /* a request larger than the buffer is refused before it is sent */
    rq.input_size = buf.size + 1;
    rc = scoreai_invoke(c, s, &rq, &r);
    DEMO_EXPECT(rc == SCOREAI_EINVAL, "request larger than the buffer refused");
    scoreai_buf_free(c, &buf);
    scoreai_close(c);
    return demo_done("demo_shm");
}
