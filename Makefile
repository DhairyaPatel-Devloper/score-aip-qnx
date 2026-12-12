# score-aip-qnx — Makefile for QNX SDP 8.0
# SPDX-License-Identifier: Apache-2.0
#
# Usage:
#   source /path/to/qnx800/qnxsdp-env.sh
#   make                  # Build for x86_64
#   make ARCH=aarch64le   # Build for ARM64
#   make clean

ARCH       ?= x86_64
CC          = qcc -Vgcc_nto$(ARCH)
CFLAGS      = -Wall -Wextra -O2 -g -Iinclude
LDFLAGS     =

# Output directory
BUILDDIR    = build/$(ARCH)

# Sources
SRV_SRCS    = src/main.c src/aip_model.c \
              src/aip_secpol.c backend/backend_stub.c
CLI_SRCS    = client/scoreai.c src/aip_shm.c
DEMO_SRCS   = demo/demo_deadline.c demo/demo_secpol.c demo/demo_priority.c demo/demo_fuzz.c demo/demo_shm.c

# Objects
SRV_OBJS    = $(patsubst %.c,$(BUILDDIR)/%.o,$(SRV_SRCS))
CLI_OBJS    = $(patsubst %.c,$(BUILDDIR)/%.o,$(CLI_SRCS))

# Targets
SRV_BIN     = $(BUILDDIR)/score-aip
DEMO_BINS   = $(BUILDDIR)/demo_deadline $(BUILDDIR)/demo_secpol $(BUILDDIR)/demo_priority $(BUILDDIR)/demo_fuzz $(BUILDDIR)/demo_shm
LIB         = $(BUILDDIR)/libscoreai.a

.PHONY: all clean

all: $(SRV_BIN) $(LIB) $(DEMO_BINS)

$(SRV_BIN): $(SRV_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) -lsecpol
	@echo "  LINK  $@"

$(LIB): $(CLI_OBJS)
	@mkdir -p $(dir $@)
	$(AR) rcs $@ $^
	@echo "  AR    $@"

$(BUILDDIR)/demo_deadline: $(BUILDDIR)/demo/demo_deadline.o $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $< -L$(BUILDDIR) -lscoreai $(LDFLAGS)
	@echo "  LINK  $@"

$(BUILDDIR)/demo_secpol: $(BUILDDIR)/demo/demo_secpol.o $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $< -L$(BUILDDIR) -lscoreai $(LDFLAGS)
	@echo "  LINK  $@"

$(BUILDDIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -rf build/

$(BUILDDIR)/demo_priority: $(BUILDDIR)/demo/demo_priority.o $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $< -L$(BUILDDIR) -lscoreai $(LDFLAGS)
	@echo "  LINK  $@"

$(BUILDDIR)/demo_fuzz: $(BUILDDIR)/demo/demo_fuzz.o $(LIB)
	@echo "  LINK  $@"
	$(Q)$(CC) $(CFLAGS) -o $@ $< $(LIB) $(LDFLAGS)

$(BUILDDIR)/demo_shm: $(BUILDDIR)/demo/demo_shm.o $(LIB)
	@echo "  LINK  $@"
	$(Q)$(CC) $(CFLAGS) -o $@ $< $(LIB) $(LDFLAGS)

# Portable core, tested on the build machine (no QNX SDP needed).
HOSTCC      ?= gcc
HOST_SRCS    = tests/host/test_model.c src/aip_model.c backend/backend_stub.c
HOST_CFLAGS  = -Wall -Wextra -Werror -std=gnu11 -g -O1 -Iinclude -pthread

.PHONY: test-host
test-host:
	@mkdir -p build/host
	$(HOSTCC) $(HOST_CFLAGS) -fsanitize=address,undefined -o build/host/test_asan $(HOST_SRCS)
	$(HOSTCC) $(HOST_CFLAGS) -fsanitize=thread -o build/host/test_tsan $(HOST_SRCS)
	build/host/test_asan
	build/host/test_tsan
