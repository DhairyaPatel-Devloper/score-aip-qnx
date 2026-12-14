/*
 * test_demo_verdict.c - the demos' verdict on deadline misses
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * With real-time priority (QNX, or Linux as root) a deadline is a promise:
 * one miss fails the run. Without it the client and the service share the
 * machine at ordinary priority, so a rare late answer is the machine's, not
 * score-aip's; more than 2% late still fails.
 */
#include <stddef.h>

#include "../demo/demo_verdict.h"
#include "test_util.h"

int main(void)
{
    CHECK_EQ(demo_deadline_verdict(0, 150, 1), 0, "real-time, no miss: pass");
    CHECK_EQ(demo_deadline_verdict(1, 150, 1), 1, "real-time, one miss: fail");
    CHECK_EQ(demo_deadline_verdict(1, 100000, 1), 1, "real-time, one miss in 100000: fail");
    CHECK_EQ(demo_deadline_verdict(0, 150, 0), 0, "ordinary priority, no miss: pass");
    CHECK_EQ(demo_deadline_verdict(1, 150, 0), 0, "ordinary priority, 1 of 150 late: pass");
    CHECK_EQ(demo_deadline_verdict(3, 150, 0), 0, "ordinary priority, 2% late: pass");
    CHECK_EQ(demo_deadline_verdict(4, 150, 0), 1, "ordinary priority, more than 2% late: fail");
    CHECK_EQ(demo_deadline_verdict(150, 150, 0), 1, "ordinary priority, all late: fail");
    CHECK_EQ(demo_deadline_verdict(0, 0, 0), 0, "no requests: no misses to judge");
    return t_done("test_demo_verdict");
}
