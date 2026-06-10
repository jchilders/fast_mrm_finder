CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra
PREFIX  ?= $(HOME)/.local
UNAME   := $(shell uname -s)

# `make`        -> serial finder; on macOS also the getattrlistbulk finder
# `make uring`  -> io_uring finder (Linux only, needs liburing-dev)

ifeq ($(UNAME),Darwin)
all: mrm mrm-bulk
else
all: mrm
endif

mrm: mrm.c
	$(CC) $(CFLAGS) -o $@ mrm.c

bulk: mrm-bulk

mrm-bulk: mrm_bulk.c
	$(CC) $(CFLAGS) -o $@ mrm_bulk.c

uring: mrm-uring

mrm-uring: mrm_uring.c
	$(CC) $(CFLAGS) -o $@ mrm_uring.c -luring

install: all
	install -d $(PREFIX)/bin
	install -m 0755 mrm $(PREFIX)/bin/mrm
	@[ -x mrm-bulk ] && install -m 0755 mrm-bulk $(PREFIX)/bin/mrm-bulk || true
	@[ -x mrm-uring ] && install -m 0755 mrm-uring $(PREFIX)/bin/mrm-uring || true

clean:
	rm -f mrm mrm-bulk mrm-uring

.PHONY: all bulk uring install clean
