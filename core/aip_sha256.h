/*
 * aip_sha256.h - SHA-256 (FIPS 180-4)
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef AIP_SHA256_H
#define AIP_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t h[8];
    uint64_t len;        /* bytes hashed so far */
    uint8_t  buf[64];
    size_t   used;
} aip_sha256_t;

void aip_sha256_init(aip_sha256_t *c);
void aip_sha256_update(aip_sha256_t *c, const void *data, size_t n);
void aip_sha256_final(aip_sha256_t *c, uint8_t out[32]);
void aip_sha256(const void *data, size_t n, uint8_t out[32]);

/* "sha256:<64 lowercase hex>" form used by the S-CORE manifest (71 chars + NUL) */
void aip_sha256_tag(const uint8_t digest[32], char out[72]);

#endif
