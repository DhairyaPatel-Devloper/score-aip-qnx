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
SRV_SRCS    = src/main.c src/aip_model.c src/aip_secpol.c src/aip_shm.c src/aip_qplms.c backend/backend_stub.c backend/backend_onnx.c
CLI_SRCS    = client/scoreai.c src/aip_shm.c
DEMO_SRCS   = demo/demo_deadline.c demo/demo_secpol.c demo/demo_priority.c demo/demo_fuzz.c demo/demo_shm.c demo/demo_stress.c

# Objects
SRV_OBJS    = $(patsubst %.c,$(BUILDDIR)/%.o,$(SRV_SRCS))
CLI_OBJS    = $(patsubst %.c,$(BUILDDIR)/%.o,$(CLI_SRCS))

# Targets
SRV_BIN     = $(BUILDDIR)/score-aip
DEMO_BINS   = $(BUILDDIR)/demo_deadline $(BUILDDIR)/demo_secpol $(BUILDDIR)/demo_priority $(BUILDDIR)/demo_fuzz $(BUILDDIR)/demo_shm $(BUILDDIR)/demo_stress
LIB         = $(BUILDDIR)/libscoreai.a

.PHONY: all clean

all: $(SRV_BIN) $(LIB) $(DEMO_BINS)

$(SRV_BIN): $(SRV_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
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

$(BUILDDIR)/demo_stress: $(BUILDDIR)/demo/demo_stress.o $(LIB)
	@echo "  LINK  $@"
	$(Q)$(CC) $(CFLAGS) -o $@ $< $(LIB) $(LDFLAGS)
