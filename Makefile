CC ?= cc
AR ?= ar
PKG_CONFIG ?= pkg-config
BUILD ?= build
TARGET ?= $(shell uname -s)
CFLAGS ?= -O2
NDEBUG ?= 0
WERROR ?= 0

BUILD_CFLAGS = $(CFLAGS)
ifeq ($(NDEBUG),1)
BUILD_CFLAGS += -DNDEBUG
else ifneq ($(NDEBUG),0)
$(error NDEBUG must be 0 or 1)
endif

STRICT = -std=c17 -Wall -Wextra -Wpedantic -Wshadow -Wconversion \
         -Wstrict-prototypes -Wmissing-prototypes -Wvla -ffp-contract=off
ifeq ($(WERROR),1)
STRICT += -Werror
else ifneq ($(WERROR),0)
$(error WERROR must be 0 or 1)
endif

CPPFLAGS += -Isrc/include -Isrc/engine -Isrc/app -Isrc/studio
LDLIBS += -lm

ENGINE = core profile prepare sample ward diagonal components classify \
         decision choice palette segment subpixel refine shadow flood review \
         regions boundary picking route paths order holes thin coverage \
         fragments mosaic mesh field crossing proximity contact minimize \
         smooth bezier fit render
RASTER = stream image png deflate inflate pnm bmp gif lzw tga tiff jpeg \
         jpeg_scan jpeg_pixels jpeg_write
VECTOR = export layers paint pdf emf dxf
COMMON = demo language messages utf8 settings transform destination output
DESKTOP = studio canvas theme truetype basic text icons nuklear widgets \
          welcome chrome panel preview overlay view edit retouch input events \
          actions picker suggestions eyedropper modal dialogs directory files \
          presets favorites batch clipboard
TESTS = check contracts language toucan reference classify choice sample ward \
        segment automatic advanced mixture refine shadow geometry route thin \
        bezier coverage mesh contact render jpeg files picking retouch studio \
        interface
LIB = $(addprefix $(BUILD)/engine/,$(addsuffix .o,$(ENGINE) $(RASTER) $(VECTOR)))
APP = $(addprefix $(BUILD)/app/,$(addsuffix .o,$(COMMON)))
UI = $(addprefix $(BUILD)/studio/,$(addsuffix .o,$(DESKTOP)))
CHECKS = $(addprefix $(BUILD)/tests/,$(addsuffix .o,$(TESTS)))
CLI = $(BUILD)/app/cli.o
ARCHIVE = $(BUILD)/libcalque.a

ifeq ($(OS),Windows_NT)
TARGET = Windows
endif

ifeq ($(TARGET),Windows)
EXE = .exe
WINDRES ?= $(if $(findstring x86_64-w64-mingw32,$(CC)),x86_64-w64-mingw32-)windres
ifneq ($(strip $(WINDRES)),)
RESOURCE = $(BUILD)/studio/resource.o
endif
CPPFLAGS += -D_WIN32_WINNT=0x0502 -DWINVER=0x0502
LDFLAGS += -static -Wl,--major-subsystem-version,5,--minor-subsystem-version,2 \
           -Wl,--major-os-version,5,--minor-os-version,2
CLI_FLAGS = -municode
BACKEND ?= windows
else ifeq ($(TARGET),Darwin)
BACKEND ?= sdl3
else
BACKEND ?= x11
endif

WINDOW_BACKEND = $(patsubst sdl3,sdl,$(BACKEND))
ifeq ($(WINDOW_BACKEND),windows)
GUI_FLAGS = -mwindows -municode
GUI_LIBS = -lcomdlg32 -lgdi32 -lshell32 -luser32
else ifeq ($(WINDOW_BACKEND),sdl)
GUI_CPP ?= $(shell $(PKG_CONFIG) --cflags sdl3)
GUI_LIBS ?= $(shell $(PKG_CONFIG) --libs sdl3)
ifeq ($(TARGET),Darwin)
GUI_EXTRA = $(BUILD)/studio/pasteboard.o
GUI_FLAGS += -Wl,-headerpad_max_install_names \
             -framework ApplicationServices -framework CoreFoundation
endif
else
ifeq ($(TARGET),FreeBSD)
GUI_CPP ?= -isystem /usr/local/include
GUI_FLAGS ?= -L/usr/local/lib
endif
GUI_LIBS = -lX11
endif

GUI = $(BUILD)/studio/main.o $(BUILD)/studio/$(WINDOW_BACKEND).o $(GUI_EXTRA)
EXAMPLE = $(BUILD)/examples/minimal.o
ART = $(BUILD)/tools/artwork.o
OBJECTS = $(LIB) $(APP) $(UI) $(GUI) $(CHECKS) $(CLI) $(EXAMPLE) \
          $(ART) $(BUILD)/tests/exercise.o $(BUILD)/tests/truncated.o

.PHONY: all cli lib studio suite check test exercise smoke example artwork clean
.PHONY: bundle reference profiles contracts check-api check-cli
all: cli studio
cli: $(BUILD)/calque$(EXE)
lib: $(ARCHIVE)
studio: $(BUILD)/calque-studio$(EXE)
example: $(BUILD)/minimal$(EXE)

$(BUILD)/studio/$(WINDOW_BACKEND).o: CPPFLAGS += $(GUI_CPP)
$(BUILD)/studio/nuklear.o: CPPFLAGS += -isystem src/vendor/nuklear
$(BUILD)/studio/nuklear.o: src/vendor/nuklear/nuklear.h

$(BUILD)/studio/resource.o: src/assets/calque.rc src/assets/calque.ico \
                            src/assets/calque.manifest
	@mkdir -p "$(@D)"
	$(WINDRES) -I src/assets -O coff -i "$<" -o "$@"

# Recompile on an assertion or diagnostic mode change, in either direction.
MODES = $(foreach n,0 1,$(foreach w,0 1,$(BUILD)/.ndebug-$(n).werror-$(w)))
MODE = $(BUILD)/.ndebug-$(NDEBUG).werror-$(WERROR)
$(MODE):
	@mkdir -p "$(@D)"
	@$(RM) $(MODES)
	@touch "$@"

$(BUILD)/%.o: src/%.c $(MODE) Makefile
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(BUILD_CFLAGS) $(STRICT) -MMD -MP -c "$<" -o "$@"

$(ARCHIVE): $(LIB)
	$(AR) rcs "$@" $^

LANG_INDEX = $(BUILD)/languages/index.txt
LANG_SOURCES = $(wildcard src/languages/*.lang)
NOTICES = src/LICENSE src/vendor/nuklear/LICENSE \
          src/examples/ghostscript/NOTICE.txt src/examples/ghostscript/AGPL-3.0.txt

# The index changes only when a catalog is added, edited or removed.
.PHONY: scan-languages
$(LANG_INDEX): scan-languages
	@sh src/tools/languages.sh "$(BUILD)/languages"

$(BUILD)/examples/tiger.png: src/examples/tiger.png
	@mkdir -p "$(@D)"
	cp "$<" "$@"

$(BUILD)/calque$(EXE) $(BUILD)/calque-studio$(EXE) $(BUILD)/suite$(EXE): \
    | $(BUILD)/examples/tiger.png $(LANG_INDEX)

$(BUILD)/calque$(EXE): $(CLI) $(APP) $(ARCHIVE)
	$(CC) $(LDFLAGS) $(CLI_FLAGS) $^ $(LDLIBS) -o "$@"

$(BUILD)/minimal$(EXE): $(EXAMPLE) $(ARCHIVE)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o "$@"

$(BUILD)/calque-studio$(EXE): $(GUI) $(UI) $(APP) $(RESOURCE) $(ARCHIVE)
	$(CC) $(LDFLAGS) $(GUI_FLAGS) $^ $(GUI_LIBS) $(LDLIBS) -o "$@"

$(BUILD)/artwork$(EXE): $(ART) $(BUILD)/studio/icons.o $(BUILD)/studio/canvas.o $(ARCHIVE)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o "$@"

artwork: $(BUILD)/artwork$(EXE)
	cd "$(BUILD)" && ./artwork$(EXE)

ifeq ($(TARGET),Darwin)
BUNDLE = $(BUILD)/Calque.app/Contents
bundle: studio artwork
	@mkdir -p "$(BUNDLE)/MacOS"
	@sh src/tools/languages.sh "$(BUNDLE)/Resources/languages"
	cp "$(BUILD)/calque-studio" "$(BUNDLE)/MacOS/"
	cp "$(BUILD)/calque.icns" "$(BUNDLE)/Resources/"
	cp src/examples/tiger.png "$(BUNDLE)/Resources/"
	cp src/examples/ghostscript/original.svg "$(BUNDLE)/Resources/tiger-original.svg"
	cat $(NOTICES) > "$(BUNDLE)/Resources/Licenses.txt"
	cp src/assets/info.plist "$(BUNDLE)/Info.plist"
endif

$(BUILD)/suite$(EXE): $(CHECKS) $(UI) $(APP) $(ARCHIVE)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o "$@"

$(BUILD)/exercise$(EXE): $(BUILD)/tests/exercise.o $(BUILD)/tests/truncated.o $(ARCHIVE)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o "$@"

exercise: $(BUILD)/exercise$(EXE)
	cd "$(BUILD)" && ./exercise$(EXE)

suite: $(BUILD)/suite$(EXE)

# The installed header is usable without private headers or a C17 compiler.
check-api:
	$(CC) -Isrc/include $(BUILD_CFLAGS) $(filter-out -std=c17,$(STRICT)) \
	    -std=c99 -fsyntax-only src/examples/minimal.c

# A buffered stdout write can report success before the device rejects it.
check-cli: $(BUILD)/calque$(EXE)
	@for file in src/languages/*.lang; do \
	    "$<" --check-lang "$$file" || exit 1; \
	done
	@if test -c /dev/full && "$<" --version >/dev/full 2>/dev/null; then \
	    echo "Expected a failing exit status for a full device" >&2; \
	    exit 1; \
	fi

check: check-api check-cli $(BUILD)/suite$(EXE)
	cd "$(BUILD)" && ./suite$(EXE)

test: check

contracts: $(BUILD)/suite$(EXE)
	cd "$(BUILD)" && ./suite$(EXE) --contracts

profiles: $(BUILD)/suite$(EXE)
	cd "$(BUILD)" && ./suite$(EXE) --profiles

reference: $(BUILD)/suite$(EXE)
	cd "$(BUILD)" && ./suite$(EXE) --reference

smoke: studio
	cd "$(BUILD)" && ./calque-studio$(EXE) --smoke

clean:
	$(RM) $(MODES) $(BUILD)/.ndebug-0 $(BUILD)/.ndebug-1
	@sh src/tools/languages.sh "$(BUILD)/languages" clean
	$(RM) $(OBJECTS) $(OBJECTS:.o=.d) $(ARCHIVE)
	$(RM) $(BUILD)/calque$(EXE) $(BUILD)/suite$(EXE)
	$(RM) $(BUILD)/calque-studio$(EXE) $(BUILD)/exercise$(EXE)
	$(RM) $(BUILD)/minimal$(EXE) $(BUILD)/artwork$(EXE) $(RESOURCE)
	$(RM) $(BUILD)/calque.ico $(BUILD)/calque.icns $(BUILD)/examples/tiger.png
ifeq ($(TARGET),Darwin)
	@sh src/tools/languages.sh "$(BUNDLE)/Resources/languages" clean
	$(RM) "$(BUNDLE)/MacOS/calque-studio" "$(BUNDLE)/Resources/calque.icns"
	$(RM) "$(BUNDLE)/Info.plist" "$(BUNDLE)/Resources/tiger.png"
	$(RM) "$(BUNDLE)/Resources/tiger-original.svg" "$(BUNDLE)/Resources/Licenses.txt"
endif

-include $(wildcard $(OBJECTS:.o=.d))

.PHONY: web check-web clean-web
ifeq ($(TARGET),Web)
# Emscripten builds the same engine and editor for the browser.
WEB ?= $(BUILD)/site
WEB_JS = $(WEB)/calque.js
WEB_OBJECTS = $(BUILD)/web/studio.o $(UI) $(APP) $(ARCHIVE)
WEB_MEMORY = -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=2097152 \
             -sINITIAL_MEMORY=33554432 -sMAXIMUM_MEMORY=2147483648
WEB_FLAGS = --no-entry -sMODULARIZE=1 -sEXPORT_NAME=CalqueModule \
            -sENVIRONMENT=web $(WEB_MEMORY) -sFORCE_FILESYSTEM=1 \
            -sINCOMING_MODULE_JS_API=wasmBinary,instantiateWasm,locateFile \
            -sEXPORTED_FUNCTIONS=@src/web/exports.json \
            -sEXPORTED_RUNTIME_METHODS=ccall,UTF8ToString,FS,HEAPU32
NODE_FLAGS = -sENVIRONMENT=node -sSINGLE_FILE=1 $(WEB_MEMORY)

# Embed only the declared catalogs, never arbitrary files from the build tree.
WEB_LANG = --embed-file "$(LANG_INDEX)@/exports/languages/index.txt" \
           $(foreach f,$(LANG_SOURCES),--embed-file "$(f)@/exports/$(f:src/%=%)")

$(WEB_JS): $(WEB_OBJECTS) src/web/exports.json Makefile $(LANG_INDEX)
	@mkdir -p "$(@D)"
	$(CC) $(BUILD_CFLAGS) $(LDFLAGS) $(WEB_FLAGS) $(WEB_LANG) \
	    $(WEB_OBJECTS) $(LDLIBS) -o "$@"

-include $(wildcard $(BUILD)/web/studio.d)

# The JavaScript loader and WebAssembly module are built together.
ifeq ($(wildcard $(WEB)/calque.wasm),)
.PHONY: $(WEB_JS)
endif

web: $(WEB_JS)
	@mkdir -p "$(WEB)/fonts"
	@sh src/tools/languages.sh "$(WEB)/languages"
	cp src/web/index.html src/web/studio.js src/web/downloads.js "$(WEB)/"
	cp src/assets/calque.ico src/examples/tiger.png \
	    src/examples/tiger-1920.png "$(WEB)/"
	cp src/web/fonts/Lato-Medium.ttf src/web/fonts/Lato-Bold.ttf \
	    "$(WEB)/fonts/"
	cp src/examples/ghostscript/original.svg "$(WEB)/tiger-original.svg"
	cat $(NOTICES) src/web/LICENSE-Emscripten.txt src/web/LICENSE-musl.txt \
	    src/web/fonts/LICENSE.txt > "$(WEB)/Licenses.txt"
	node src/web/portable.mjs "$(WEB)" "$(WEB)/../calque.html"

$(BUILD)/suite.js: $(CHECKS) $(UI) $(APP) $(ARCHIVE) Makefile \
                   src/tests/web.js src/examples/tiger.png $(LANG_INDEX)
	$(CC) $(BUILD_CFLAGS) $(LDFLAGS) $(NODE_FLAGS) --pre-js src/tests/web.js \
	    --embed-file src/examples/tiger.png@/exports/examples/tiger.png \
	    $(WEB_LANG) \
	    $(filter %.o %.a,$^) $(LDLIBS) -o "$@"

$(BUILD)/exercise.js: $(BUILD)/tests/exercise.o $(BUILD)/tests/truncated.o \
                      $(ARCHIVE) Makefile
	$(CC) $(BUILD_CFLAGS) $(LDFLAGS) $(NODE_FLAGS) $(filter %.o %.a,$^) $(LDLIBS) -o "$@"

check-web: web $(BUILD)/suite.js $(BUILD)/exercise.js
	node src/tests/archives.mjs
	node "$(BUILD)/suite.js"
	node "$(BUILD)/suite.js" --profiles
	node "$(BUILD)/suite.js" --reference
	node "$(BUILD)/exercise.js"

clean-web: clean
	$(RM) $(BUILD)/suite.js $(BUILD)/exercise.js
	$(RM) $(BUILD)/web/studio.o $(BUILD)/web/studio.d
	$(RM) $(WEB_JS) $(WEB)/calque.wasm $(WEB)/../calque.html
	$(RM) $(WEB)/index.html $(WEB)/studio.js $(WEB)/downloads.js
	$(RM) $(WEB)/calque.ico $(WEB)/tiger.png $(WEB)/tiger-1920.png
	$(RM) $(WEB)/tiger-original.svg
	$(RM) $(WEB)/fonts/Lato-Medium.ttf $(WEB)/fonts/Lato-Bold.ttf
	@sh src/tools/languages.sh "$(WEB)/languages" clean
	$(RM) $(WEB)/Licenses.txt

else
web check-web clean-web:
	$(MAKE) TARGET=Web CC=emcc AR=emar BUILD="$(BUILD)/wasm" WEB="$(BUILD)/web" $@
endif
