/*
 * demo_shm.c — Sealed shared memory zero-copy demo
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Demonstrates the lifecycle:
 *   1. Allocate a shared memory buffer
 *   2. Write input data into it
 *   3. Seal it (read-only) so the service cannot tamper
 *   4. Pass the handle to the AI service
 *   5. Verify the data is intact
 *   6. Revoke and free
 */

#include <stdio.h>
#include <string.h>
#include <signal.h>
#include "aip_shm.h"

int main(void) {
    printf("=== score-aip-qnx: Sealed Shared Memory Demo ===\n\n");

    /* 1. Allocate */
    aip_shm_buf_t buf;
    int rc = aip_shm_alloc(4096, &buf);
    if (rc != 0) {
        fprintf(stderr, "shm_alloc failed\n");
        return 1;
    }
    printf("  Allocated 4096-byte buffer (fd=%d, handle=0x%llx)\n",
           buf.fd, (unsigned long long)buf.handle);

    /* 2. Write input data */
    const char *input = "{\"image\": \"frame_001.raw\", \"width\": 640, \"height\": 480}";
    memcpy(buf.ptr, input, strlen(input) + 1);
    printf("  Wrote %zu bytes of input data\n", strlen(input) + 1);

    /* 3. Seal — buffer is now read-only */
    rc = aip_shm_seal(&buf);
    printf("  Seal: %s\n", rc == 0 ? "OK (buffer is now read-only)" : "FAILED");

    /* 4. Verify seal: writing should SIGSEGV (we catch it) */
    /* On QNX, writing to sealed memory triggers SIGSEGV */
    /* We just verify the data is still readable */
    int intact = (memcmp(buf.ptr, input, strlen(input) + 1) == 0);
    printf("  Data integrity after seal: %s\n",
           intact ? "PASS (unchanged)" : "FAIL (corrupted)");

    /* 5. The handle (buf.handle) would be passed to the AI service
     *    via devctl AIP_CMD_INVOKE with input_shm = buf.handle.
     *    The service maps it read-only and reads the input. */
    printf("  Handle 0x%llx ready for IPC transfer\n",
           (unsigned long long)buf.handle);

    /* 6. Revoke — no further mapping possible */
    aip_shm_revoke(&buf);
    printf("  Revoked handle\n");

    /* 7. Free */
    aip_shm_free(&buf);
    printf("  Freed buffer\n");

    printf("\n=== Sealed SHM Demo complete ===\n");
    return 0;
}
