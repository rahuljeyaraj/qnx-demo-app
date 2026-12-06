# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
#
# Builds demo-app for QNX SDP 8.0 (aarch64le) with qcc, with LVGL from the
# submodule ext/lvgl, and runs the host unit tests. See docs/build.md.
#
#   make          build build/aarch64le/demo-app and music-rx (needs
#                 the SDP environment, source <sdp>/qnxsdp-env.sh, and
#                 SOCKETCAN_INC)
#   make music-rx build build/aarch64le/music-rx only (needs the SDP
#                 environment, not SOCKETCAN_INC or LVGL)
#   make check    build and run the host tests (gcc, no SDP needed)
#   make tools    build the test tools in tools/ (needs the SDP
#                 environment)
#   make clean    remove build/
#   make help     list the targets

OUT	= build/aarch64le
APP	= $(OUT)/demo-app
RX	= $(OUT)/music-rx
LIBLV	= $(OUT)/liblvgl.a

# LVGL, as a git submodule at the release in docs/build.md.
LVGL	= ext/lvgl

# Directory holding hw/socketcan.h from QNX's SocketCAN project
# (<checkout>/lib/can/public). Required: the header is not in the SDP and
# not in this repository.
SOCKETCAN_INC ?=
SOCKETCAN_URL = https://github.com/qnx/socketcan
# The qnx/socketcan commit the app is built and tested with.
SOCKETCAN_COMMIT = 6e86ea4

QCC	= qcc -Vgcc_ntoaarch64le
AR	= ntoaarch64-ar
# Attaches the use message (the __USAGE block of src/main.c) and the
# version to the program, for "use" and "use -i" on the target.
USEMSG	= usemsg

# The version, from the one place it is set.
VERSION	:= $(shell sed -n 's/^.*APP_VERSION "\(.*\)".*$$/\1/p' src/version.h)

# Each source file is built with one of four flag sets:
#   APP   the app's QNX code: process, display, pages, CAN and UDP
#         ports, the gateway's feed, the IMU's readers, the busy job
#         and the climate page's reader
#   QNX   QNX code with neither LVGL nor SocketCAN: music-rx, and the
#         sockets and the log that both programs use
#   PORT  portable C99 (the light, the ambient light, the colour wheel,
#         the gateway page's table, counts and lanes, the music stream,
#         its status and its levels, the IMU page's tilt); only
#         standard C headers, also built by the host tests
#   LV    LVGL itself, with its own warnings left to LVGL
# The font of the screen's text is built in from src/font.S.
APP_SRCS = src/main.c src/display.c src/ui.c src/ui_light.c \
	   src/ui_ambient.c src/ui_gateway.c src/ui_music.c src/ui_imu.c \
	   src/ui_climate.c src/can.c src/udp.c src/feed.c src/imu_rd.c \
	   src/busy.c src/rht_rd.c
QNX_SRCS = src/sock.c src/log.c src/music_rx.c
PORT_SRCS = src/light.c src/ambient.c src/wheel.c src/gateway.c \
	    src/stream.c src/music_status.c src/levels.c src/tilt.c
FONT	= $(LVGL)/scripts/built_in_font/Montserrat-Medium.ttf

# LVGL's headers are system headers here, so that our warnings flags do
# not apply to them. lv_conf.h is found in src/.
LV_INC	= -DLV_CONF_INCLUDE_SIMPLE -Isrc -isystem $(LVGL)
# include/ has the public headers of the IMU and SHT4x drivers.
APP_CFLAGS = -std=gnu11 -Wall -Wextra -Werror $(LV_INC) \
	     -isystem $(SOCKETCAN_INC) -Iinclude
QNX_CFLAGS = -std=gnu11 -Wall -Wextra -Werror
PORT_CFLAGS = -std=c99 -Wall -Wextra -Werror
LV_CFLAGS = -std=gnu11 $(LV_INC)

COMMON_CFLAGS = -O2 -g $(DEPFLAGS)
# Header dependencies. qcc ignores a bare -MMD, so pass it to the
# preprocessor directly, which also needs the object name (-MT).
DEPFLAGS = -Wp,-MMD,$(@:.o=.d),-MP,-MT,$@
# Screen in libscreen, the BSD socket API in libsocket (not in libc), the
# system log in libslog2.
LDLIBS	= -lscreen -lsocket -lslog2 -lm
# music-rx: the sound card through libasound, sockets, the system log,
# and the maths of its levels.
RX_LDLIBS = -lasound -lsocket -lslog2 -lm

# Every LVGL source file except LVGL's drivers, which this app replaces
# with its own (src/display.c), and the GPU and vendor drawing back ends,
# which the Raspberry Pi does not use.
LV_SKIP	= drivers draw/dma2d draw/espressif draw/eve draw/nanovg \
	  draw/nema_gfx draw/nxp draw/opengles draw/renesas draw/sdl \
	  draw/vg_lite draw/sw/arm2d draw/sw/blend/arm2d \
	  draw/sw/blend/helium draw/sw/blend/riscv_v draw/convert/helium
rwildcard = $(foreach d,$(wildcard $1*),$(call rwildcard,$d/,$2) \
	    $(filter $(subst *,%,$2),$d))
LV_SRCS	:= $(sort $(filter-out $(foreach d,$(LV_SKIP),$(LVGL)/src/$(d)/%), \
	   $(call rwildcard,$(LVGL)/src/,*.c)))

APP_OBJS = $(APP_SRCS:src/%.c=$(OUT)/%.o)
QNX_OBJS = $(QNX_SRCS:src/%.c=$(OUT)/%.o)
PORT_OBJS = $(PORT_SRCS:src/%.c=$(OUT)/%.o)
LV_OBJS	= $(LV_SRCS:$(LVGL)/%.c=$(OUT)/lvgl/%.o)
FONT_OBJ = $(OUT)/font.o
OBJS	= $(APP_OBJS) $(QNX_OBJS) $(PORT_OBJS) $(LV_OBJS) $(FONT_OBJ)
# What each program links, besides LVGL and the libraries.
APP_LINK = $(APP_OBJS) $(FONT_OBJ) $(OUT)/sock.o $(OUT)/log.o \
	   $(filter-out $(OUT)/stream.o $(OUT)/music_status.o,$(PORT_OBJS))
RX_LINK	= $(OUT)/music_rx.o $(OUT)/sock.o $(OUT)/log.o $(OUT)/stream.o \
	  $(OUT)/music_status.o $(OUT)/levels.o

.DEFAULT_GOAL = all
.PHONY: all check clean help tools music-rx
# qcc can leave a partial object behind when the compiler fails.
.DELETE_ON_ERROR:

# Goals that run qcc. check, clean and help work without the SDP. The
# app's goals also need SocketCAN's header and LVGL; tools and music-rx
# do not.
QCC_GOALS = $(filter-out check clean help,$(or $(MAKECMDGOALS),all))
APP_GOALS = $(filter-out tools music-rx,$(QCC_GOALS))

ifneq ($(QCC_GOALS),)
ifeq ($(QNX_TARGET),)
$(error QNX_TARGET is not set. Run "source <sdp>/qnxsdp-env.sh" first; see docs/build.md)
endif
ifeq ($(VERSION),)
$(error APP_VERSION not found in src/version.h)
endif
endif
ifneq ($(APP_GOALS),)
ifeq ($(SOCKETCAN_INC),)
$(error SOCKETCAN_INC is not set. Clone $(SOCKETCAN_URL) (tested at commit $(SOCKETCAN_COMMIT)) and pass SOCKETCAN_INC=<checkout>/lib/can/public; see docs/build.md)
endif
ifeq ($(wildcard $(SOCKETCAN_INC)/hw/socketcan.h),)
$(error $(SOCKETCAN_INC)/hw/socketcan.h not found. SOCKETCAN_INC must name <checkout>/lib/can/public of $(SOCKETCAN_URL))
endif
ifeq ($(wildcard $(LVGL)/lvgl.h),)
$(error $(LVGL)/lvgl.h not found. Run "git submodule update --init"; see docs/build.md)
endif
endif

all: $(APP) $(RX)

$(APP): $(APP_LINK) $(LIBLV) src/version.h
	$(QCC) -o $@ $(APP_LINK) $(LIBLV) $(LDLIBS)
	$(USEMSG) -i VERSION=$(VERSION) $@ src/main.c

music-rx: $(RX)

$(RX): $(RX_LINK) src/version.h
	$(QCC) -o $@ $(RX_LINK) $(RX_LDLIBS)
	$(USEMSG) -i VERSION=$(VERSION) $@ src/music_rx.c

$(LIBLV): $(LV_OBJS)
	rm -f $@
	$(AR) rcs $@ $(LV_OBJS)

$(APP_OBJS): $(OUT)/%.o: src/%.c | $(OUT)
	$(QCC) $(COMMON_CFLAGS) $(APP_CFLAGS) -c -o $@ $<

$(QNX_OBJS): $(OUT)/%.o: src/%.c | $(OUT)
	$(QCC) $(COMMON_CFLAGS) $(QNX_CFLAGS) -c -o $@ $<

$(PORT_OBJS): $(OUT)/%.o: src/%.c | $(OUT)
	$(QCC) $(COMMON_CFLAGS) $(PORT_CFLAGS) -c -o $@ $<

# .incbin takes the font's path from the repository's top, where make
# runs.
$(FONT_OBJ): src/font.S $(FONT) | $(OUT)
	$(QCC) -c -o $@ src/font.S

$(LV_OBJS): $(OUT)/lvgl/%.o: $(LVGL)/%.c
	@mkdir -p $(@D)
	$(QCC) $(COMMON_CFLAGS) $(LV_CFLAGS) -c -o $@ $<

# The test tools: QNX programs of one file each, not part of the app.
TOOLS	= $(OUT)/inject-touch

tools: $(TOOLS)

$(OUT)/inject-touch: tools/inject-touch.c | $(OUT)
	$(QCC) -O2 -g -std=gnu11 -Wall -Wextra -Werror -o $@ $< -lscreen

$(OUT):
	mkdir -p $@

check:
	$(MAKE) -C tests check

clean:
	rm -rf build

help:
	@echo "Targets:"
	@echo "  all    build $(APP) and $(RX)"
	@echo "         (default; needs the QNX SDP, SOCKETCAN_INC and the"
	@echo "         LVGL submodule)"
	@echo "  music-rx  build $(RX) only (needs the QNX SDP)"
	@echo "  check  build and run the host tests (needs gcc)"
	@echo "  tools  build the test tools in tools/ (needs the QNX SDP)"
	@echo "  clean  remove build/"

# Header dependencies from the last qcc build. Read only for qcc goals: on
# Windows they hold drive-letter paths that other hosts' make rejects.
ifneq ($(QCC_GOALS),)
-include $(OBJS:.o=.d)
endif
