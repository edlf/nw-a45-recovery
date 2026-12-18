# Zee's Recovery for the Walkman NW-A45.
#
#   make host                                -> build/host/zees_recovery_sim
#                                               (the PC simulator, see src/sim_platform.c)
#   make shots                               host build, then screenshots of every
#                                               screen into build/shots/
#   make clean                               build/; make distclean also deps/
#
# The device build takes Buildroot's compiler, its FreeType (through
# pkg-config) and its LVGL (sonix-lvgl):
#   make CROSS_CC=... CROSS_STRIP=... PKG_CONFIG_TARGET=... LVGL_DIR=...
#                                            -> build/device/zees_recovery
# There is no Buildroot package for it in br2-walkman yet.
#
# The simulator's LVGL and FreeType are fetched here, under deps/ (not in
# git), on first use:
#   deps/lvgl/               LVGL $(LVGL_REF), fetched (the folder has to be
#                            called lvgl: sources include "lvgl/lvgl.h")
#   build/host-freetype/     FreeType $(FT_VER), static, for the MiSans face
#                            (src/style.c)
# LVGL is built once into build/lvgl/.

DEPS = $(CURDIR)/deps
LVGL_VER = 9.6.0
# Which LVGL the simulator fetches: beside br2-walkman, the one its Buildroot
# package builds for the device (SONIX_LVGL_VERSION, a commit or a tag), so
# the version is set in one place. On its own, this repository takes the
# v$(LVGL_VER) tag.
LVGL_TREE_MK = $(CURDIR)/../br2-walkman/package/sonix-lvgl/sonix-lvgl.mk
ifneq ($(wildcard $(LVGL_TREE_MK)),)
LVGL_REF := $(strip $(shell sed -n 's/^SONIX_LVGL_VERSION *= *//p' $(LVGL_TREE_MK)))
ifeq ($(LVGL_REF),)
$(error no SONIX_LVGL_VERSION in $(LVGL_TREE_MK))
endif
else
LVGL_REF := v$(LVGL_VER)
endif
LVGL_URL = https://github.com/lvgl/lvgl.git
# A commit is fetched alone (it has no name to clone by); a tag is fetched
# with its name, so the check below can find it.
LVGL_REFSPEC := $(if $(shell echo '$(LVGL_REF)' | grep -Ex '[0-9a-f]{40}'),$(LVGL_REF),refs/tags/$(LVGL_REF):refs/tags/$(LVGL_REF))
LVGL_DIR ?= $(DEPS)/lvgl
FT_VER = 2.13.3
FT_SHA256 = 0550350666d427c74daeb85d5ac7bb353acba5f76956395995311a9c6f063289
FT_TARBALL = $(DEPS)/freetype-$(FT_VER).tar.xz
FT_URL = https://download.savannah.gnu.org/releases/freetype/freetype-$(FT_VER).tar.xz
FT_URL_MIRROR = https://downloads.sourceforge.net/project/freetype/freetype2/$(FT_VER)/freetype-$(FT_VER).tar.xz
FT_SRC = $(DEPS)/freetype-$(FT_VER)
# The face the recovery draws with: MiSans Regular, for the root fs and the
# simulator.
FONT = $(CURDIR)/assets/fonts/default.otf

# The device build: Buildroot's compiler and FreeType.
CROSS_CC ?=
CROSS_STRIP ?=
PKG_CONFIG_TARGET ?= pkg-config
ifeq ($(filter host shots clean distclean,$(MAKECMDGOALS)),)
ifeq ($(CROSS_CC),)
$(error the device build needs CROSS_CC, CROSS_STRIP, PKG_CONFIG_TARGET and LVGL_DIR from Buildroot; `make host` builds the simulator)
endif
FT_CFLAGS := $(shell $(PKG_CONFIG_TARGET) --cflags freetype2)
FT_LIBS := $(shell $(PKG_CONFIG_TARGET) --libs freetype2)
endif

# LVGL is cloned before the source list below is read (not for `make clean`
# or `make distclean`), and has to be the pinned commit: a moved tag or a
# tampered clone stops the build.
ifeq ($(filter clean distclean,$(MAKECMDGOALS)),)
ifeq ($(wildcard $(LVGL_DIR)/lvgl.h),)
$(info fetching LVGL $(LVGL_REF) into $(LVGL_DIR))
$(shell mkdir -p $(DEPS) && git init -q $(LVGL_DIR) && \
	git -C $(LVGL_DIR) fetch -q --depth 1 $(LVGL_URL) $(LVGL_REFSPEC) && \
	git -C $(LVGL_DIR) checkout -q FETCH_HEAD >&2)
endif
ifneq ($(origin LVGL_DIR),command line)
LVGL_HAVE := $(shell git -C $(LVGL_DIR) rev-parse HEAD 2>/dev/null)
LVGL_WANT := $(shell git -C $(LVGL_DIR) rev-parse -q --verify '$(LVGL_REF)^{commit}' 2>/dev/null)
ifneq ($(LVGL_HAVE),$(LVGL_WANT))
$(warning $(LVGL_DIR) is at '$(LVGL_HAVE)', not $(LVGL_REF).)
$(warning In it: git fetch --depth 1 $(LVGL_URL) $(LVGL_REFSPEC) && git checkout FETCH_HEAD)
$(error or remove it (make distclean) to fetch it again)
endif
endif
endif

VERSION := $(shell git -C $(CURDIR) describe --always --dirty 2>/dev/null || echo unknown)
# The version is passed with -D, which make does not see as an input: it is
# also kept in build/version.txt, rewritten only when it changes, and the
# files that print it depend on that (below), so a new commit rebuilds them.
VERSION_STAMP = build/version.txt
ifeq ($(filter clean distclean,$(MAKECMDGOALS)),)
ifneq ($(file < $(VERSION_STAMP)),$(VERSION))
$(shell mkdir -p build)
$(file > $(VERSION_STAMP),$(VERSION))
endif
endif

# The CPU (the MT8590's Cortex-A7) is what Buildroot's compiler targets.
CFLAGS = -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -MMD -MP -D_FILE_OFFSET_BITS=64 \
		 -ffunction-sections -fdata-sections \
		 -I$(CURDIR) -I$(LVGL_DIR)/.. -I$(LVGL_DIR) $(FT_CFLAGS) -DLV_CONF_INCLUDE_SIMPLE=1
LVGL_CFLAGS = $(filter-out -Wextra -Wno-unused-parameter,$(CFLAGS)) -w
APP_CFLAGS = $(CFLAGS) -DZEES_RECOVERY_VERSION='"$(VERSION)"'
LDFLAGS = -Wl,--gc-sections
LDLIBS = $(FT_LIBS) -lpthread -lm

BUILD = build/device
BIN = $(BUILD)/zees_recovery

ALL_SRCS := $(wildcard src/*.c)
APP_SRCS := $(ALL_SRCS)
LVGL_SRCS := $(shell find $(LVGL_DIR)/src -type f -name '*.c' 2>/dev/null)
LVGL_OBJS = $(LVGL_SRCS:$(LVGL_DIR)/src/%.c=build/lvgl/%.o)

# The device build leaves out the simulator; the simulator leaves out what
# talks to the hardware.
SIM_SRCS := $(wildcard src/sim_*.c)
HW_SRCS := src/device.c src/storage.c src/input.c
APP_SRCS := $(filter-out $(SIM_SRCS),$(APP_SRCS))
APP_OBJS = $(APP_SRCS:src/%.c=$(BUILD)/%.o)

.PHONY: all clean distclean host shots
all: $(BIN)

$(LVGL_DIR)/lvgl.h:
	@echo "no LVGL in $(LVGL_DIR) (the clone failed?)" >&2; exit 1

$(FT_TARBALL):
	@mkdir -p $(DEPS)
	wget -q -O $@.part $(FT_URL) || wget -q -O $@.part $(FT_URL_MIRROR)
	echo "$(FT_SHA256)  $@.part" | sha256sum -c --quiet - || \
		{ rm -f $@.part; echo "$(FT_TARBALL): not the FreeType $(FT_VER) release (sha256)" >&2; exit 1; }
	mv $@.part $@

$(FT_SRC)/configure: $(FT_TARBALL)
	rm -rf $(FT_SRC) && tar -C $(DEPS) -xf $(FT_TARBALL) && touch $@

$(BIN): $(APP_OBJS) $(LVGL_OBJS)
	@echo "link $@"
	@$(CROSS_CC) $(LDFLAGS) -o $@.debug $^ $(LDLIBS)
	$(CROSS_STRIP) -o $@ $@.debug
	@echo "built $@ ($(VERSION), $$(du -h $@ | cut -f1)); symbols in $@.debug"

$(BUILD)/%.o: src/%.c lv_conf.h | $(LVGL_DIR)/lvgl.h
	@mkdir -p $(dir $@)
	$(CROSS_CC) $(APP_CFLAGS) -c $< -o $@

build/lvgl/%.o: $(LVGL_DIR)/src/%.c lv_conf.h
	@mkdir -p $(dir $@)
	@$(CROSS_CC) $(LVGL_CFLAGS) -c $< -o $@

# ---------------------------------------------------------------------------
# The simulator, built with the PC's own gcc. SDL2 (libsdl2-dev) gives it a
# window; without it only the headless screenshot mode is there.

HOST_CC ?= gcc
SDL_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null)
SDL_LIBS := $(shell pkg-config --libs sdl2 2>/dev/null)
HAVE_SDL := $(if $(SDL_LIBS),1,0)
HOST_BUILD_DIR = build/host
HOST_BIN = $(HOST_BUILD_DIR)/zees_recovery_sim
HOST_FT = $(CURDIR)/build/host-freetype/install
HOST_CFLAGS_BASE = -O1 -g -Wall -MMD -MP -D_FILE_OFFSET_BITS=64 -DHOST_BUILD=1 -DSIM_HAVE_SDL=$(HAVE_SDL) \
				   -I$(CURDIR) -I$(LVGL_DIR)/.. -I$(LVGL_DIR) -I$(HOST_FT)/include/freetype2 \
				   -DLV_CONF_INCLUDE_SIMPLE=1 $(SDL_CFLAGS)
HOST_CFLAGS = $(HOST_CFLAGS_BASE) -Wextra -Wno-unused-parameter -Wno-format-truncation \
			  -DZEES_RECOVERY_VERSION='"$(VERSION) (simulator)"' \
			  -DSIM_FONT_FILE='"$(FONT)"'
HOST_SRCS = $(filter-out $(HW_SRCS),$(ALL_SRCS))
HOST_OBJS = $(HOST_SRCS:src/%.c=$(HOST_BUILD_DIR)/%.o)
# LVGL's objects depend on whether SDL is in.
HOST_LVGL_DIR = build/host-lvgl-sdl$(HAVE_SDL)
HOST_LVGL_OBJS = $(LVGL_SRCS:$(LVGL_DIR)/src/%.c=$(HOST_LVGL_DIR)/%.o)

host: $(HOST_BIN)

$(HOST_FT)/lib/libfreetype.a: $(FT_SRC)/configure
	@echo "building FreeType for the host in build/host-freetype"
	@rm -rf build/host-freetype && mkdir -p build/host-freetype/obj
	@cd build/host-freetype/obj && sh $(FT_SRC)/configure --prefix=$(HOST_FT) --disable-shared --enable-static \
		--with-zlib=no --with-bzip2=no --with-png=no --with-harfbuzz=no --with-brotli=no >../configure.log 2>&1 && \
		$(MAKE) >../make.log 2>&1 && $(MAKE) install >../install.log 2>&1 || \
		{ echo "FreeType host build failed, see build/host-freetype/*.log" >&2; exit 1; }

$(HOST_OBJS) $(HOST_LVGL_OBJS): | $(HOST_FT)/lib/libfreetype.a

$(HOST_BIN): $(HOST_OBJS) $(HOST_LVGL_OBJS)
	@echo "link $@"
	@$(HOST_CC) -o $@ $^ $(HOST_FT)/lib/libfreetype.a $(SDL_LIBS) -lz -lpthread -lm
	@echo "built $@ (SDL window: $(if $(filter 1,$(HAVE_SDL)),yes,no - install libsdl2-dev))"

$(HOST_BUILD_DIR)/%.o: src/%.c lv_conf.h | $(LVGL_DIR)/lvgl.h
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_CFLAGS) -c $< -o $@

$(HOST_LVGL_DIR)/%.o: $(LVGL_DIR)/src/%.c lv_conf.h
	@mkdir -p $(dir $@)
	@$(HOST_CC) $(HOST_CFLAGS_BASE) -w -c $< -o $@

shots: $(HOST_BIN)
	rm -rf build/shots
	cd $(HOST_BUILD_DIR) && ./zees_recovery_sim --shots $(CURDIR)/build/shots

# build/ only: deps/ (LVGL, FreeType) stays; `make distclean` removes it too.
clean:
	rm -rf build

distclean: clean
	rm -rf $(DEPS)

# The sources that print the version (ZEES_RECOVERY_VERSION).
VERSIONED = main ui
$(VERSIONED:%=$(BUILD)/%.o) $(VERSIONED:%=$(HOST_BUILD_DIR)/%.o): $(VERSION_STAMP)

-include $(APP_OBJS:.o=.d) $(LVGL_OBJS:.o=.d) $(HOST_OBJS:.o=.d) $(HOST_LVGL_OBJS:.o=.d)
