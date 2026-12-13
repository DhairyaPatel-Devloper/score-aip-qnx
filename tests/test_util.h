/*
 * test_util.h - tiny test harness
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TEST_UTIL_H
#define TEST_UTIL_H

#include <stdio.h>
#include <stdlib.h>

static int t_fail, t_pass;

#define CHECK(cond, ...) do {                                             \
        if (cond) { t_pass++; }                                           \
        else { t_fail++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
               fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); }     \
    } while (0)

#define CHECK_EQ(a, b, what) do {                                         \
        long _a = (long)(a), _b = (long)(b);                              \
        CHECK(_a == _b, "%s: got %ld, want %ld", what, _a, _b);           \
    } while (0)

static int t_done(const char *suite)
{
    printf("%s: %d passed, %d failed\n", suite, t_pass, t_fail);
    return t_fail ? 1 : 0;
}

#endif
