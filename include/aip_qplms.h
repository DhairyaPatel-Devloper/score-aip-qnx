/*
 * aip_qplms.h — QPLMS (Process Lifecycle Management) integration
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef AIP_QPLMS_H
#define AIP_QPLMS_H

/*
 * Register with QPLMS for automatic restart on crash.
 * Returns 0 on success or if QPLMS is not available.
 */
int  aip_qplms_register(const char *service_name, int verbose);

/*
 * Send a heartbeat to QPLMS (call periodically from main loop).
 * No-op if QPLMS is not active.
 */
int  aip_qplms_heartbeat(void);

/*
 * Unregister from QPLMS (clean shutdown).
 */
void aip_qplms_unregister(void);

/*
 * Returns 1 if QPLMS is active and monitoring this process.
 */
int  aip_qplms_is_active(void);

#endif /* AIP_QPLMS_H */
