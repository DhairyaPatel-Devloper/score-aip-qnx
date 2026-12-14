# score-aip-qnx - build for QNX OS 8.0 (qcc) or Linux (gcc)
# SPDX-License-Identifier: Apache-2.0
#
#   source ~/qnx800/qnxsdp-env.sh && make qnx        # QNX 8.0, x86_64 (QEMU)
#   make qnx ARCH=aarch64le                          # QNX 8.0, Raspberry Pi 5 / ARM
#   make                                             # Linux host build (CI, development)
#   make test                                        # Linux unit + end-to-end tests
#   make sanitize | make tsan                        # tests under ASan+UBSan / TSan
#   make qnx-check                                   # compile-check QNX sources on Linux
#   make version | make dist                         # release version; tarballs in build/dist
#
# Backends are chosen at build time (S-CORE feat_req__ai_platform__static_backend):
#   make BACKENDS="stub mlp llm onnx"       (default)
#   onnx is the ONNX Runtime adapter for QM models: the library is opened with dlopen() at
#   start-up ($SCOREAI_ORT_LIB or the loader path), so nothing from ONNX Runtime is needed
#   to build, and without it the runtime shows as unavailable.
# QNX without libsecpol or libslog2: make qnx SECPOL=0 SLOG2=0
# Without the no-new-code lock (-X then refuses to start): make qnx NOCODE=0

# The release version lives in include/scoreai_version.h only (docs/RELEASING.md).
VERSION   := $(shell sed -n 's/^\#define SCOREAI_VERSION_STRING "\(.*\)"/\1/p' include/scoreai_version.h)

TARGET    ?= linux
ARCH      ?= x86_64
BACKENDS  ?= stub mlp llm onnx
SECPOL    ?= 1
SLOG2     ?= 1
NOCODE    ?= 1

ifeq ($(TARGET),qnx)
  CC       := qcc -Vgcc_nto$(ARCH)
  # qcc ignores -MMD/-MP (it writes no .d file), so a changed header would
  # rebuild nothing; give them to the preprocessor, with the object's real path.
  DEPFLAGS  = -Wp,-MMD,$(@:.o=.d) -Wp,-MP -Wp,-MT,$@
  AR       := $(shell command -v nto$(subst aarch64le,aarch64,$(ARCH))-ar 2>/dev/null || echo ar)
  OSDIR    := os/qnx
  BUILD    := build/qnx-$(ARCH)
  OSFLAGS  := -D_QNX_SOURCE
  OSLIBS   := -lm
  DEMOLIBS := -lsocket
  ifeq ($(SECPOL),1)
    OSFLAGS += -DAIP_HAVE_SECPOL
    OSLIBS  += -lsecpol
  endif
  ifeq ($(SLOG2),1)
    OSFLAGS += -DAIP_HAVE_SLOG2
    OSLIBS  += -lslog2
  endif
else
  CC       ?= gcc
  DEPFLAGS := -MMD -MP
  AR       ?= ar
  OSDIR    := os/linux
  BUILD    ?= build/linux
  OSFLAGS  := -D_GNU_SOURCE
  OSLIBS   := -lm -lpthread
endif

ifeq ($(NOCODE),0)
  OSFLAGS += -DAIP_NOCODE_OFF
endif

WARN      := -Wall -Wextra -Wno-unused-parameter
CFLAGS    ?= -O2 -g
CFLAGS    += -std=gnu11 $(WARN) $(OSFLAGS) -Iinclude -Icore -Iclient \
             -Ithird_party/jsmn -Ithird_party/monocypher $(EXTRA_CFLAGS)
LDFLAGS   += $(EXTRA_LDFLAGS)

BE_SRCS   := backends/aip_backends.c
ifneq ($(filter stub,$(BACKENDS)),)
  CFLAGS  += -DAIP_HAVE_STUB
  BE_SRCS += backends/backend_stub.c
endif
ifneq ($(filter mlp,$(BACKENDS)),)
  CFLAGS  += -DAIP_HAVE_MLP
  BE_SRCS += backends/backend_mlp.c
endif
ifneq ($(filter llm,$(BACKENDS)),)
  CFLAGS  += -DAIP_HAVE_LLM
  BE_SRCS += backends/backend_llm.c
endif
ifneq ($(filter onnx,$(BACKENDS)),)
  # ONNX Runtime's C API header, version 14 (third_party/README.md)
  CFLAGS  += -DAIP_HAVE_ONNX -isystem third_party/onnxruntime
  BE_SRCS += backends/backend_onnx.c
  ifneq ($(TARGET),qnx)
    OSLIBS += -ldl                  # dlopen(); in libc on QNX and in glibc 2.34+
  endif
endif

CORE_SRCS := core/aip_core.c core/aip_pkg.c core/aip_metrics.c core/aip_sha256.c core/aip_util.c \
             core/aip_supervise.c core/aip_blackbox.c core/aip_heartbeat.c core/aip_monitor.c \
             third_party/monocypher/monocypher.c third_party/monocypher/monocypher-ed25519.c
SRV_SRCS  := $(CORE_SRCS) $(BE_SRCS) $(wildcard $(OSDIR)/aip_*.c)
LIB_SRCS  := client/scoreai.c $(OSDIR)/scoreai_transport_$(notdir $(OSDIR)).c

SRV_OBJS  := $(patsubst %.c,$(BUILD)/%.o,$(SRV_SRCS))
LIB_OBJS  := $(patsubst %.c,$(BUILD)/%.o,$(LIB_SRCS))
LIB       := $(BUILD)/libscoreai.a
SRV       := $(BUILD)/score-aip
CLI       := $(BUILD)/scoreai
DEMOS     := demo_deadline demo_mixed demo_lifecycle demo_secpol demo_shm demo_fuzz demo_stress demo_priority \
             demo_drive demo_budget demo_restart demo_async demo_safety_gate demo_death demo_odd demo_onnx
DEMO_BINS := $(addprefix $(BUILD)/,$(DEMOS))

.PHONY: all linux qnx test codelab-check sanitize tsan qnx-check models clean version dist

all: $(SRV) $(CLI) $(LIB) $(DEMO_BINS)

linux:
	$(MAKE) TARGET=linux
qnx:
	$(MAKE) TARGET=qnx ARCH=$(ARCH)

$(SRV): $(SRV_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) $(OSLIBS)

$(LIB): $(LIB_OBJS)
	@mkdir -p $(dir $@)
	$(AR) rcs $@ $^

$(CLI): $(BUILD)/tools/scoreai_cli.o $(LIB)
	$(CC) $(CFLAGS) -o $@ $< $(LIB) $(LDFLAGS) $(OSLIBS)

$(BUILD)/demo_%: $(BUILD)/demo/demo_%.o $(LIB)
	$(CC) $(CFLAGS) -o $@ $< $(LIB) $(LDFLAGS) $(OSLIBS) $(DEMOLIBS)

$(BUILD)/demo/demo_drive.o: demo/drive_http.h demo/drive_ui.h demo/demo_common.h

# The page is embedded in the binary; the generated header is committed.
demo/drive_ui.h: demo/drive_ui.html tools/embed_html.py
	python3 tools/embed_html.py $< $@

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c -o $@ $<

# Header dependencies (-MMD): a changed header rebuilds every object using it.
-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)

# ---- Linux tests -------------------------------------------------------
TEST_BINS := $(BUILD)/test_core $(BUILD)/test_pkg $(BUILD)/test_backends $(BUILD)/test_nocode $(BUILD)/test_demo_verdict
$(BUILD)/test_%: $(BUILD)/tests/test_%.o $(filter-out $(BUILD)/$(OSDIR)/aip_server_linux.o,$(SRV_OBJS))
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) $(OSLIBS)

# A stand-in for libonnxruntime (tests/fake_ort.c): the ONNX Runtime
# adapter's tests load it through SCOREAI_ORT_LIB, as they would the real one.
FAKE_ORT := $(BUILD)/libfakeort.so
$(FAKE_ORT): tests/fake_ort.c third_party/onnxruntime/onnxruntime_c_api.h
	@mkdir -p $(dir $@)
	$(CC) -std=gnu11 -O1 -g -fPIC -shared $(WARN) -isystem third_party/onnxruntime $(EXTRA_CFLAGS) \
	      -o $@ $< $(EXTRA_LDFLAGS)

test: all $(TEST_BINS) $(if $(filter onnx,$(BACKENDS)),$(FAKE_ORT))
	BUILD=$(BUILD) tests/run_tests.sh

# Run docs/CODELAB.md as a reader would: every command, in order, in one
# shell, and check each output the codelab shows (tools/check_codelab.py).
codelab-check: all
	python3 tools/check_codelab.py

sanitize:
	$(MAKE) BUILD=build/asan EXTRA_CFLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -O1" \
	        EXTRA_LDFLAGS="-fsanitize=address,undefined" test

tsan:
	$(MAKE) BUILD=build/tsan EXTRA_CFLAGS="-fsanitize=thread -O1" EXTRA_LDFLAGS="-fsanitize=thread" test

# QNX checks that run on a Linux host (CI). Not a substitute for qcc.
#  1. Every source of the QNX build (os/qnx, core, backends, client, CLI,
#     demos) is compiled with -nostdinc against a stub QNX sysroot
#     (tests/qnx_sysroot, written from the QNX 8.0 docs), with and without
#     libsecpol, warnings as errors. A glibc-only call is an error here.
#  2. No Linux-only call outside os/linux.
QNX_CHECK_SRCS := $(wildcard os/qnx/*.c) core/aip_core.c core/aip_pkg.c core/aip_metrics.c \
                  core/aip_sha256.c core/aip_util.c core/aip_supervise.c core/aip_blackbox.c core/aip_heartbeat.c core/aip_monitor.c $(wildcard backends/backend_*.c) \
                  backends/aip_backends.c client/scoreai.c tools/scoreai_cli.c $(wildcard demo/*.c)
GCC_INC        := $(shell gcc -print-file-name=include)
LINUX_ONLY     := memfd_create|accept4|SO_PEERCRED|F_ADD_SEALS|epoll_|eventfd|signalfd|getrandom|SOCK_SEQPACKET
qnx-check:
	@for sp in "" "-DAIP_HAVE_SECPOL -DAIP_HAVE_SLOG2"; do for f in $(QNX_CHECK_SRCS); do \
	  printf "  QNX %-34s %s\n" $$f "$$sp"; \
	  gcc -std=gnu11 -fsyntax-only -ffreestanding -nostdinc -isystem $(GCC_INC) $(WARN) -Werror \
	      -D__QNX__ -D_QNX_SOURCE $$sp -DAIP_HAVE_STUB -DAIP_HAVE_MLP -DAIP_HAVE_LLM -DAIP_HAVE_ONNX \
	      -Itests/qnx_sysroot -isystem third_party/onnxruntime -Iinclude -Icore -Iclient \
	      -Ithird_party/jsmn -Ithird_party/monocypher \
	      $$f || exit 1; \
	done; done
	@# demo_fuzz.c has a raw-socket branch for Linux and a devctl branch for QNX
	@if grep -nE '$(LINUX_ONLY)' $(filter-out demo/demo_fuzz.c,$(QNX_CHECK_SRCS)); then \
	  echo "qnx-check: Linux-only call outside os/linux"; exit 1; fi
	@echo "qnx-check: OK (stub sysroot; build with qcc for the real proof)"

models:
	tools/build_models.sh

# ---- releases ------------------------------------------------------------
version:
	@echo $(VERSION)

# build/dist/score-aip-qnx-<version>-src.tar.gz: the tagged source (git archive)
# build/dist/score-aip-qnx-<version>-<target>-<arch>.tar.gz: binaries of the
#   current TARGET (make dist after make, or after make qnx with TARGET=qnx),
#   the signed model packages, the deployment config and the public key
DIST_NAME := score-aip-qnx-$(VERSION)
DIST_BIN  := $(DIST_NAME)-$(TARGET)-$(ARCH)
dist: all
	@rm -rf build/dist/$(DIST_BIN) && mkdir -p build/dist/$(DIST_BIN)/bin build/dist/$(DIST_BIN)/models/trust
	git archive --format=tar.gz --prefix=$(DIST_NAME)/ -o build/dist/$(DIST_NAME)-src.tar.gz HEAD
	cp $(SRV) $(CLI) $(DEMO_BINS) build/dist/$(DIST_BIN)/bin/
	cp -r include $(LIB) LICENSE README.md docs/CHANGELOG.md build/dist/$(DIST_BIN)/
	cp -r models/packages models/deploy.conf build/dist/$(DIST_BIN)/models/
	cp models/trust/dev.pub build/dist/$(DIST_BIN)/models/trust/
	tar -C build/dist -czf build/dist/$(DIST_BIN).tar.gz $(DIST_BIN)
	rm -rf build/dist/$(DIST_BIN)
	cd build/dist && sha256sum $(DIST_NAME)-*.tar.gz > $(DIST_NAME)-SHA256SUMS
	@ls -l build/dist

clean:
	rm -rf build/
