# SPDX-License-Identifier: MIT
#
# Shared settings library: schema, validation and KConfig compatible ini I/O.
# Plain C, no desktop dependencies, so the daemon and both settings pages can
# link it.

CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -Wall -Wextra -Werror -std=gnu11
CPPFLAGS += -I.

all: test-settings sv1-settings-tool

test-settings: test-settings.c sv1-settings.c sv1-settings.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ test-settings.c sv1-settings.c $(LDFLAGS)

sv1-settings-tool: sv1-settings-tool.c sv1-settings.c sv1-settings.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ sv1-settings-tool.c sv1-settings.c $(LDFLAGS)

check: test-settings
	./test-settings

clean:
	rm -f test-settings sv1-settings-tool

.PHONY: all check clean
