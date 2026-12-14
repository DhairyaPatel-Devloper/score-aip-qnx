#!/usr/bin/env python3
"""A stand-in for a score-aip of another protocol, for the end-to-end test.

Listens on the Linux transport's socket (SOCK_SEQPACKET) and answers every
request frame with ENOSYS, which is what a service that does not know the
handshake answers: the client library reports SCOREAI_EVERSION.

  python3 tests/fake_old_service.py <socket path>

SPDX-License-Identifier: Apache-2.0
"""
import errno
import os
import socket
import struct
import sys

FRAME = struct.Struct("<IIIi")      # aip_frame_t: cmd, request_id, len, status


def main():
    path = sys.argv[1]
    s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    s.bind(path)
    s.listen(4)
    try:
        while True:
            c, _ = s.accept()
            with c:
                while True:
                    try:
                        m = c.recv(65536)
                    except OSError:
                        break
                    if len(m) < FRAME.size:
                        break
                    cmd, rid, _, _ = FRAME.unpack_from(m)
                    c.send(FRAME.pack(cmd, rid, 0, errno.ENOSYS))
    finally:
        os.unlink(path)


if __name__ == "__main__":
    main()
