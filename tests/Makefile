# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
#
# Host unit tests for the portable code. Needs a C99 compiler and GNU
# make, no QNX SDP.
#
#   make check
#   make check CC=gcc CFLAGS="-Wall -Wextra -Werror -g \
#       -fsanitize=address,undefined -fno-sanitize-recover=all"

CC	?= cc
CFLAGS	?= -Wall -Wextra -Werror -g
# Kept out of CFLAGS so a CFLAGS given on the command line cannot drop it.
STD	= -std=c99 -pedantic
CPPFLAGS += -I../src

BUILD	= ../build/host
TESTS	= test_light test_ambient test_wheel test_gateway test_stream \
	  test_levels test_tilt
BINS	= $(TESTS:%=$(BUILD)/%)

# Sources each test program links besides its own file and the harness.
SRCS_test_light = ../src/light.c
SRCS_test_ambient = ../src/ambient.c
SRCS_test_wheel = ../src/wheel.c
SRCS_test_gateway = ../src/gateway.c
SRCS_test_stream = ../src/stream.c ../src/music_status.c
SRCS_test_levels = ../src/levels.c
SRCS_test_tilt = ../src/tilt.c

HARNESS	= t.c t.h
HDRS	= ../src/frames.h ../src/light.h ../src/ring_msgs.h \
	  ../src/ambient.h ../src/wheel.h ../src/gateway.h ../src/stream.h \
	  ../src/music_status.h ../src/levels.h ../src/tilt.h
# The C library's maths, for the wheel, the levels and the tilt.
LDLIBS	= -lm

.PHONY: all check clean FORCE
.DELETE_ON_ERROR:

all: $(BINS)

check: $(BINS)
	@fail=0; \
	for t in $(BINS); do \
		echo "# $${t##*/}"; \
		$$t || fail=1; \
	done; \
	exit $$fail

# Rebuild everything when the compiler or the flags change, so a run with
# sanitizers never reuses binaries built without them.
$(BUILD)/flags: FORCE | $(BUILD)
	@echo '$(CC) $(STD) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS)' | \
	    cmp -s - $@ || \
	    echo '$(CC) $(STD) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS)' > $@

.SECONDEXPANSION:
$(BINS): $(BUILD)/%: %.c $$(SRCS_$$*) $(HARNESS) $(HDRS) $(BUILD)/flags \
    | $(BUILD)
	$(CC) $(STD) $(CPPFLAGS) $(CFLAGS) -o $@ $< t.c $(SRCS_$*) \
	    $(LDFLAGS) $(LDLIBS)

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)
