/*
 * scoreai_version.h - the one place the release version lives
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Semantic Versioning (https://semver.org). Bump it here and nowhere else;
 * docs/RELEASING.md lists the steps of a release. The service, the client
 * library, the CLI, `make dist` and the release workflow all read it.
 *
 * Before 1.0.0 a MINOR release may change the wire protocol: AIP_PROTO_VERSION
 * in aip_proto.h says which protocol this release speaks, and a client and a
 * service that speak different ones refuse each other (SCOREAI_EVERSION).
 */
#ifndef SCOREAI_VERSION_H
#define SCOREAI_VERSION_H

#define SCOREAI_VERSION_MAJOR 0
#define SCOREAI_VERSION_MINOR 6
#define SCOREAI_VERSION_PATCH 21
#define SCOREAI_VERSION_STRING "0.6.21"

/* One number to compare against: 0x00060e for 0.6.14. */
#define SCOREAI_VERSION_NUMBER \
    ((SCOREAI_VERSION_MAJOR << 16) | (SCOREAI_VERSION_MINOR << 8) | SCOREAI_VERSION_PATCH)

#endif
