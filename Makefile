CC      = gcc
CFLAGS  = -Wall -Wextra -std=c99 -O2
LDFLAGS =

# Detect if zlib is available
ZLIB_CHECK := $(shell pkg-config --exists zlib 2>/dev/null && echo yes)
ifeq ($(ZLIB_CHECK),yes)
    CFLAGS  += -DPIX_USE_ZLIB $(shell pkg-config --cflags zlib)
    LDFLAGS += $(shell pkg-config --libs zlib)
    $(info zlib found — compression enabled)
else
    $(info zlib not found — building without compression support)
endif

.PHONY: all clean test

all: example

example: c/examples/example.c c/pix.c c/pix.h
	$(CC) $(CFLAGS) -Ic/ -o $@ c/examples/example.c c/pix.c $(LDFLAGS)

test: example
	./example

clean:
	rm -f example test_output.pix test_output.pixv
