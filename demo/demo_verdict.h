/*
 * demo_verdict.h - the demos' verdict on deadline misses
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * With real-time priority (QNX, or Linux as root) a deadline is a promise:
 * one miss fails the run. Without it the client and the service share the
 * machine at ordinary priority with everything else running there (a CI
 * runner, a sanitizer build), so a rare late answer is the machine's, not
 * score-aip's. More than 2% late still fails: a planner holding perception
 * up would make far more answers late than that.
 */
#ifndef DEMO_VERDICT_H
#define DEMO_VERDICT_H

#include <stddef.h>

/* 0 to pass, 1 to fail. rt: the run had real-time priority. */
static inline int demo_deadline_verdict(size_t misses, size_t n, int rt)
{
    if (rt)
        return misses ? 1 : 0;
    return misses * 50 > n ? 1 : 0;
}

#endif
