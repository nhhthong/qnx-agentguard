# SPDX-License-Identifier: MIT
CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -O2 -g
CPPFLAGS = -D_POSIX_C_SOURCE=200809L -DAG_HAVE_TLS -Iinclude -Itarget/core -Itarget/third_party
LDLIBS   = -lssl -lcrypto -lpthread -lm
SAN      = -fsanitize=address,undefined -fno-omit-frame-pointer
TSAN     = -fsanitize=thread -fno-omit-frame-pointer
# A hung test fails after this many seconds instead of hanging the run.
TMO      = timeout 100

CORE_SRC = target/core/vehicle.c target/core/latency.c target/core/controller.c \
           target/core/proto_line.c target/core/agentd_core.c target/core/server.c \
           target/core/events.c target/core/devctl_check.c target/core/mock_llm.c \
           target/third_party/cJSON.c
CORE_SRC += target/core/manifest.c
CORE_SRC += target/core/llm_conf.c
CORE_SRC += target/core/llm_http.c
TEST_SRC = target/tests/test_core.c
SIM_SRC  = target/sim/agsim.c
HDRS     = $(wildcard include/*.h target/core/*.h target/third_party/*.h)
B        = build/host

.PHONY: host test-host test-tsan test-py test qnx-check agentd-link-check qnx clean

host: $(B)/test_core $(B)/agsim

$(B)/test_core: $(CORE_SRC) $(TEST_SRC) $(HDRS)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $(CORE_SRC) $(TEST_SRC) $(LDLIBS)

$(B)/test_core_san: $(CORE_SRC) $(TEST_SRC) $(HDRS)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) $(SAN) $(CPPFLAGS) -o $@ $(CORE_SRC) $(TEST_SRC) $(LDLIBS)

$(B)/test_core_tsan: $(CORE_SRC) $(TEST_SRC) $(HDRS)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) $(TSAN) $(CPPFLAGS) -o $@ $(CORE_SRC) $(TEST_SRC) $(LDLIBS)

# Data races in the keepalive, CHAT and server threads (T-10, T-15 found theirs only by hand).
test-tsan: $(B)/test_core_tsan
	$(TMO) $(B)/test_core_tsan

test-host: $(B)/test_core_san
	$(TMO) $(B)/test_core_san
	scripts/test-check-secrets.sh

$(B)/agsim: $(CORE_SRC) $(SIM_SRC) $(HDRS)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $(CORE_SRC) $(SIM_SRC) $(LDLIBS)

# LLM transport probe (T-11), driven by host/tests/test_transport.py; built with sanitizers.
$(B)/llm_probe: target/tests/llm_probe.c target/core/llm_http.c $(HDRS)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) $(SAN) $(CPPFLAGS) -o $@ target/tests/llm_probe.c target/core/llm_http.c $(LDLIBS)
host: $(B)/llm_probe
test-py: $(B)/llm_probe

test-py: $(B)/agsim
	$(TMO) python3 -m pytest -q host/tests

test: test-host test-py

# Syntax-check QNX-only code on Linux against declaration stubs (no qcc needed).
QNX_SRC  = $(wildcard target/qnx/*.c)
QNX_STUB = target/tests/qnx_stubs
qnx-check:
	$(CC) -std=c11 -Wall -Wextra -Werror=implicit-function-declaration -fsyntax-only \
	    -D__QNX__ -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -I$(QNX_STUB) -Iinclude -Itarget/core -Itarget/third_party $(QNX_SRC)
	scripts/check-verify-tags.sh
	$(MAKE) --no-print-directory agentd-link-check

# Real QNX build (owner, with QNX SDP 8.0 sourced): make qnx ARCH=x86_64 | aarch64le
ARCH    ?= x86_64
QCC      = qcc -Vgcc_nto$(ARCH)
QB       = build/qnx-$(ARCH)
qnx: $(QB)/cpu_hog $(QB)/safety_ctrl $(QB)/agentd

$(QB)/cpu_hog: target/qnx/cpu_hog.c
	@mkdir -p $(QB)
	$(QCC) -std=c11 -Wall -Wextra -O2 -o $@ $<

# verify on QNX: -D_QNX_SOURCE exposes QNX extensions under -std=c11
SAFETY_SRC = target/qnx/safety_ctrl.c target/core/vehicle.c target/core/latency.c \
             target/core/controller.c target/core/proto_line.c target/core/devctl_check.c \
             target/third_party/cJSON.c
$(QB)/safety_ctrl: $(SAFETY_SRC) $(HDRS)
	@mkdir -p $(QB)
	$(QCC) -std=c11 -Wall -Wextra -O2 -D_QNX_SOURCE -Iinclude -Itarget/core -Itarget/third_party \
	    -o $@ $(SAFETY_SRC) -lslog2 -lm

AGENTD_SRC = target/qnx/agentd.c target/core/agentd_core.c target/core/proto_line.c \
             target/core/server.c target/core/events.c target/third_party/cJSON.c
AGENTD_SRC += target/core/llm_conf.c
AGENTD_SRC += target/core/manifest.c target/core/mock_llm.c target/core/llm_http.c
# verify on QNX: -lsocket for the TCP server, -lslog2 for logging
# verify on QNX: OpenSSL 3 ships in the SDP (-lssl -lcrypto) and its libs are on the image
AGENTD_LIBS = -lssl -lcrypto
$(QB)/agentd: $(AGENTD_SRC) $(HDRS)
	@mkdir -p $(QB)
	$(QCC) -std=c11 -Wall -Wextra -O2 -D_QNX_SOURCE -DAG_HAVE_TLS -Iinclude -Itarget/core -Itarget/third_party \
	    -o $@ $(AGENTD_SRC) $(AGENTD_LIBS) -lsocket -lslog2 -lm

# Host link of agentd's portable part: a core file missing from AGENTD_SRC fails here, not on qcc.
agentd-link-check: $(AGENTD_SRC) target/tests/agentd_link_main.c $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(CPPFLAGS) -o build/agentd-link-check \
	    $(filter-out target/qnx/%,$(AGENTD_SRC)) target/tests/agentd_link_main.c $(AGENTD_LIBS) -lpthread -lm

clean:
	rm -rf build
