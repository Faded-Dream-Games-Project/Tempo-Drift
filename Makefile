# ---------------------------------------------------------------------------
# Tempo Drift — build
#
# A single `make` on Linux builds the game. The raylib dependency is
# resolved in this order:
#   1. pkg-config raylib        (e.g. Debian: libraylib-dev)
#   2. system-wide -lraylib    (e.g. installed to /usr/local)
#   3. vendored build          (tools/vendor-deps.sh downloads pinned
#                               raylib 5.5 + raygui 5.0 into vendor/)
#
# Targets:
#   make            build the game            -> build/tempo_drift
#   make test       build and run unit tests
#   make smoke      headless smoke run of the real binary (xvfb if available)
#   make vendor     only download/build vendored deps
#   make clean      remove build outputs
#
# Useful variables:
#   make OPT=-g DEBUG=1     debug build (disables optimizations)
#   make JOBS=8             parallel jobs for the vendored raylib build
# ---------------------------------------------------------------------------

CC      ?= cc
AR      ?= ar
CSTD    := -std=c11
WARN    := -Wall -Wextra -Wpedantic
OPT     ?= -O2
UNAME   := $(shell uname -s 2>/dev/null || echo Unknown)

ifeq ($(DEBUG),1)
  OPT := -O0 -g
endif

# --- raylib discovery --------------------------------------------------------
RAYLIB_PKG_OK    := $(shell pkg-config --exists raylib 2>/dev/null && echo 1)
RAYLIB_SYSTEM_OK := $(shell printf 'int main(void){return 0;}' | $(CC) -x c - -lraylib -o /dev/null 2>/dev/null && echo 1)

RAYGUI_H := vendor/raygui/raygui.h
RAYLIB_A := vendor/raylib/lib/libraylib.a

ifeq ($(RAYLIB_PKG_OK),1)
  RAYLIB_CFLAGS := $(shell pkg-config --cflags raylib)
  RAYLIB_LIBS   := $(shell pkg-config --libs raylib)
else ifeq ($(RAYLIB_SYSTEM_OK),1)
  RAYLIB_CFLAGS :=
  RAYLIB_LIBS   := -lraylib
else
  RAYLIB_CFLAGS := -Ivendor/raylib/include
  ifeq ($(UNAME),Darwin)
    RAYLIB_LIBS := $(RAYLIB_A) -framework OpenGL -framework Cocoa -framework IOKit \
                   -framework CoreAudio -framework CoreVideo
  else ifeq ($(UNAME),Linux)
    RAYLIB_LIBS := $(RAYLIB_A) -lGL -lX11 -lXrandr -lXinerama -lXi -lXcursor \
                   -lm -lpthread -ldl -lrt
  else
    RAYLIB_LIBS := $(RAYLIB_A) -lopengl32 -lgdi32 -lwinmm -lshell32
  endif
endif

# --- sources -----------------------------------------------------------------
# decode-only libraries are vendored; stb_vorbis is NOT compiled separately
# because raylib already embeds it (linker resolves the symbols), we only
# use its header declarations.
GAME_SRC := $(wildcard src/*.c src/*/*.c)
GAME_OBJ := $(patsubst %.c,build/%.o,$(GAME_SRC))
DEPS     := $(GAME_OBJ:.o=.d)

# Pure-logic sources (no raylib): used by the unit tests.
SIM_SRC := src/core/log.c src/core/json.c src/core/sha256.c \
           src/levels/level.c src/game/player.c src/game/world.c \
           src/audio/analysis.c
SIM_OBJ := $(patsubst %.c,build/%.o,$(SIM_SRC))

TEST_SRC := $(wildcard tests/*.c)
TEST_OBJ := $(TEST_SRC:.c=)

CFLAGS_ALL := $(CSTD) $(WARN) $(OPT) -Isrc -Ivendor/raygui -Ivendor/decoders $(RAYLIB_CFLAGS)
LDLIBS     := $(RAYLIB_LIBS) -lm

BIN  := build/tempo_drift
TEST := build/td_tests

.PHONY: all test smoke vendor clean dirs

all: $(BIN)

$(BIN): $(GAME_OBJ) $(VENDOR_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS_ALL) -o $@ $(GAME_OBJ) $(LDLIBS)
	@echo "== built $(BIN)"

# --- vendored dependency guard ------------------------------------------------
# raygui + decode headers are always vendored; raylib only when not on system.
VENDOR_HEADERS := vendor/raygui/raygui.h vendor/decoders/dr_wav.h \
                  vendor/decoders/dr_mp3.h vendor/decoders/dr_flac.h \
                  vendor/decoders/stb_vorbis.c
$(VENDOR_HEADERS) $(RAYLIB_A): vendor
vendor:
	@if [ "$(RAYLIB_PKG_OK)$(RAYLIB_SYSTEM_OK)" = "" ] || [ ! -f vendor/raygui/raygui.h ] || [ ! -f vendor/decoders/stb_vorbis.c ]; then \
	    if [ "$(RAYLIB_PKG_OK)$(RAYLIB_SYSTEM_OK)" != "" ]; then TD_SKIP_RAYLIB=1 bash tools/vendor-deps.sh; \
	    else bash tools/vendor-deps.sh; fi; \
	else echo "-- vendored deps present"; fi

# --- compile rules -------------------------------------------------------------
# When using a system raylib, check it provides the dr_flac symbols the game
# needs for FLAC files (the vendored build always does). If not, decode.c
# compiles its own dr_flac copy.
ifeq ($(RAYLIB_PKG_OK)$(RAYLIB_SYSTEM_OK),)
  DECODE_CFLAGS :=
else
  RAYLIB_FLAC_OK := $(shell printf 'extern void drflac_close(void*); int main(void){drflac_close(0); return 0;}' \
      | $(CC) -x c - $(filter-out -lm,$(RAYLIB_LIBS)) -o /dev/null 2>/dev/null && echo 1)
  ifeq ($(RAYLIB_FLAC_OK),1)
    DECODE_CFLAGS :=
  else
    DECODE_CFLAGS := -DTD_OWN_DRFLAC
  endif
endif

build/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS_ALL) -MMD -MP -c $< -o $@

build/src/audio/decode.o: src/audio/decode.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS_ALL) $(DECODE_CFLAGS) -MMD -MP -c $< -o $@

# --- tests (no raylib needed) ---------------------------------------------------
test: $(TEST)
	$(TEST)

$(TEST): $(SIM_OBJ) $(TEST_SRC)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS_ALL) -o $@ $(SIM_OBJ) $(TEST_SRC) -lm
	@echo "== built $(TEST)"

# --- headless smoke run -----------------------------------------------------------
smoke: $(BIN)
	./tools/smoke.sh

clean:
	rm -rf build

dirs:
	@mkdir -p build

-include $(DEPS)
