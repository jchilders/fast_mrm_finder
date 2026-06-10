CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -D_FORTIFY_SOURCE=2 -fstack-protector-strong
PREFIX  ?= $(HOME)/.local

# One source, one binary. mrm.c picks the walker at compile time:
# getattrlistbulk(2) on macOS, portable serial walk elsewhere.

mrm: mrm.c
	$(CC) $(CFLAGS) -o $@ mrm.c

install: mrm
	install -d $(PREFIX)/bin
	install -m 0755 mrm $(PREFIX)/bin/mrm

clean:
	rm -f mrm mrm-serial

.PHONY: install clean
