CC ?= cc
CFLAGS ?= -std=gnu11 -Wall -Wextra -Wno-unused-parameter
CPPFLAGS += -I../../src/portal -I.

# Add new test binaries here (each needs a test_<name>.c and a rule below).
TESTS = test_h264

.PHONY: all run clean

all: $(TESTS)

test_h264: test_h264.c annexb.h ../../src/portal/h264.c ../../src/portal/h264.h
	$(CC) $(CFLAGS) $(CPPFLAGS) test_h264.c ../../src/portal/h264.c -o $@

run: all
	@set -e; for t in $(TESTS); do ./$$t; done

clean:
	rm -f $(TESTS)
