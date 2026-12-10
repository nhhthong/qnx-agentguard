# SPDX-License-Identifier: MIT
CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -O2 -g
CPPFLAGS = -D_POSIX_C_SOURCE=200809L -DAG_HAVE_TLS -Iinclude -Itarget/core
LDLIBS   = -lssl -lcrypto -lpthread -lm
SAN      = -fsanitize=address,undefined -fno-omit-frame-pointer

CORE_SRC = target/core/vehicle.c
TEST_SRC = target/tests/test_core.c
B        = build/host

.PHONY: host test-host test clean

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

clean:
	rm -rf build
