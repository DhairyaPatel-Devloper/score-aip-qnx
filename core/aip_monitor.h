/*
 * aip_monitor.h - operating-domain monitor: is this input like the training data?
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * A model package may carry monitor/domain.aipm (docs/FORMATS.md, AIPM v1),
 * listed and hashed in the signed manifest like every other file. It holds
 * what the model was trained on:
 *
 *   - trained bounds: per input element, the smallest and largest value in
 *     the training data (groups may say 0 means "no reading": not checked);
 *   - optionally a novelty network (AIPW v1, run by the native MLP runtime)
 *     that reconstructs the standardised input; its mean squared error over
 *     the readings, divided by the threshold fitted on the training data, is
 *     the novelty score (above 1: unlike the training data).
 *
 * The service checks every request to a monitored model before the model
 * runs, on a private copy of the input, and runs the model on that copy, so
 * the model sees exactly the bytes that were checked.
 */
#ifndef AIP_MONITOR_H
#define AIP_MONITOR_H

#include <stddef.h>
#include <stdint.h>

#define AIP_MONITOR_FILE "monitor/domain.aipm"

enum {
    AIP_MON_CHECKED = 0x1,   /* the model has a monitor and it ran */
    AIP_MON_BOUNDS  = 0x2,   /* a value outside its trained bounds (or not a number) */
    AIP_MON_NOVEL   = 0x4    /* novelty score above 1 */
};

typedef struct aip_monitor aip_monitor_t;
typedef struct aip_monitor_state aip_monitor_state_t;   /* per session: never shared */

typedef struct {
    uint32_t flags;          /* AIP_MON_* */
    float    novelty;        /* novelty score / threshold; 0 without a novelty network */
    char     detail[64];     /* the first value outside its bounds, else the novelty */
} aip_monitor_result_t;

/* Parse and validate a monitor for a model with n_inputs float32 inputs.
 * 0 on success; -1 for a malformed file or one made for another input size. */
int  aip_monitor_load(const uint8_t *buf, size_t len, uint32_t n_inputs, aip_monitor_t **out);
void aip_monitor_free(aip_monitor_t *m);
size_t aip_monitor_bytes(const aip_monitor_t *m);

aip_monitor_state_t *aip_monitor_state_new(const aip_monitor_t *m);
void aip_monitor_state_free(aip_monitor_state_t *s);

/* Check one input of exactly n_inputs float32 values (len in bytes). The
 * input is copied into the state first and *checked points at that copy.
 * 0 on success, -1 if len is wrong (r->flags is then 0). */
int  aip_monitor_check(const aip_monitor_t *m, aip_monitor_state_t *s, const void *in, size_t len,
                       aip_monitor_result_t *r, const void **checked);

#endif
