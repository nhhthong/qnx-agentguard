# SPDX-License-Identifier: MIT
CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -O2 -g
CPPFLAGS = -D_POSIX_C_SOURCE=200809L -DAG_HAVE_TLS -Iinclude -Itarget/core
LDLIBS   = -lssl -lcrypto -lpthread -lm
SAN      = -fsanitize=address,undefined -fno-omit-frame-pointer

CORE_SRC = target/core/vehicle.c target/core/latency.c target/core/controller.c
TEST_SRC = target/tests/test_core.c
B        = build/host

.PHONY: host test-host test qnx-check qnx clean

host: $(B)/test_core

$(B)/test_core: $(CORE_SRC) $(TEST_SRC) $(wildcard include/*.h target/core/*.h)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $(CORE_SRC) $(TEST_SRC) $(LDLIBS)

$(B)/test_core_san: $(CORE_SRC) $(TEST_SRC) $(wildcard include/*.h target/core/*.h)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) $(SAN) $(CPPFLAGS) -o $@ $(CORE_SRC) $(TEST_SRC) $(LDLIBS)

test-host: $(B)/test_core_san
	$(B)/test_core_san
	scripts/test-check-secrets.sh

test: test-host

# Syntax-check QNX-only code on Linux against declaration stubs (no qcc needed).
QNX_SRC  = $(wildcard target/qnx/*.c)
QNX_STUB = target/tests/qnx_stubs
qnx-check:
	$(CC) -std=c11 -Wall -Wextra -Werror=implicit-function-declaration -fsyntax-only \
	    -D__QNX__ -D_POSIX_C_SOURCE=200809L -I$(QNX_STUB) -Iinclude -Itarget/core $(QNX_SRC)

# Real QNX build (owner, with QNX SDP 8.0 sourced): make qnx ARCH=x86_64 | aarch64le
ARCH    ?= x86_64
QCC      = qcc -Vgcc_nto$(ARCH)
QB       = build/qnx-$(ARCH)
qnx: $(QB)/cpu_hog

$(QB)/cpu_hog: target/qnx/cpu_hog.c
	@mkdir -p $(QB)
	$(QCC) -std=c11 -Wall -Wextra -O2 -o $@ $<

clean:
	rm -rf build
