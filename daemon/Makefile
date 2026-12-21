# SPDX-License-Identifier: MIT
#
# Build helper for the daemon.  The RPM (packaging/bazzite-sv1-tweaks.spec) uses
# this Makefile too, so keep it dependency free.

PREFIX  ?= /usr
DESTDIR ?=
CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -Wall -Wextra -std=gnu11
LDLIBS  += -lm

all: sv1-touchpad

sv1-touchpad: sv1-touchpad.c ../config/sv1-settings.c ../config/sv1-settings.h
	$(CC) $(CPPFLAGS) -I../config $(CFLAGS) -o $@ sv1-touchpad.c ../config/sv1-settings.c $(LDFLAGS) $(LDLIBS)

# no hardware, no root needed
check: sv1-touchpad
	./sv1-touchpad --selftest
	./sv1-touchpad --test-filter
	./sv1-touchpad --test-config-watch

install: sv1-touchpad
	install -D -m0755 sv1-touchpad $(DESTDIR)$(PREFIX)/bin/sv1-touchpad
	install -D -m0644 ../systemd/sv1-touchpad.service \
		$(DESTDIR)$(PREFIX)/lib/systemd/user/sv1-touchpad.service
	install -D -m0644 ../udev/70-sv1-touchpad.rules \
		$(DESTDIR)$(PREFIX)/lib/udev/rules.d/70-sv1-touchpad.rules

clean:
	rm -f sv1-touchpad

.PHONY: all check install clean
