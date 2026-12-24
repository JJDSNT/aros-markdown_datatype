# The portable C99 core and its tests, which need no AROS, and the commands that
# build the class for AROS (native/Makefile does the work). In an AROS source
# tree, mmakefile.src builds the class instead. Start with: make help
CC ?= cc
AR ?= ar
PYTHON ?= python3
MD4C_DIR ?= build/deps/md4c
SPEC_DIR ?= build/deps/specs
BUILD ?= build
CPPFLAGS += -Iinclude -I$(MD4C_DIR) -DMD4C_USE_UTF8
CFLAGS ?= -O2 -g
CORE_WARN = -std=c99 -Wall -Wextra -Wpedantic -Werror
DEP_WARN = -std=c99
OBJS = $(BUILD)/amdt.o $(BUILD)/amdt_layout.o $(BUILD)/amdt_selection.o $(BUILD)/amdt_display.o $(BUILD)/amdt_action.o $(BUILD)/amdt_viewer.o $(BUILD)/amdt_syntax.o $(BUILD)/amdt_textrows.o $(BUILD)/amdt_fontinfo.o $(BUILD)/amdt_plain.o $(BUILD)/amdt_pool.o $(BUILD)/amdt_picture.o $(BUILD)/md4c.o $(BUILD)/entity.o

.PHONY: help doctor setup datatype install all deps check-deps test sanitize clean
PROFILE ?= bidi
help:
	@echo "make doctor       show what this machine can build and what is missing"
	@echo "make test         build and test the portable core on Linux; needs no AROS"
	@echo
	@echo "The class, with your own AROS build:"
	@echo "make setup AROS_BUILD=dir       choose it, once"
	@echo "make datatype PROFILE=native    the light view, with AROS alone (seconds)"
	@echo "make datatype PROFILE=bidi      the rich view; first time some minutes. Also cairo"
	@echo "make install PROFILE=... DEST=dir    copy it into the AROS system in dir"
	@echo
	@echo "Inside an AROS source tree: mmakefile.src, see docs/build.md"
	@echo
	@echo "make all          the portable library and amdt-dump, in build/"
	@echo "make clean        remove what the core built"

doctor:
	@sh tools/doctor.sh

setup:
	@AROS_BUILD="$(AROS_BUILD)" AROS_CC="$(AROS_CC)" AROS_SDK="$(AROS_SDK)" AROS_TOOLS="$(AROS_TOOLS)" sh tools/setup-aros.sh

datatype:
	@sh tools/build-datatype.sh "$(PROFILE)"

install:
	@sh tools/install-datatype.sh "$(PROFILE)" "$(DEST)"

all: $(BUILD)/libamdt.a $(BUILD)/amdt-dump

deps:
	$(PYTHON) tools/fetch_md4c.py --dir "$(MD4C_DIR)"

check-deps: $(MD4C_DIR)/md4c.c
	$(PYTHON) tools/fetch_md4c.py --check --dir "$(MD4C_DIR)"

# Fetched the first time. The other files come with the first one.
$(MD4C_DIR)/md4c.c:
	$(PYTHON) tools/fetch_md4c.py --dir "$(MD4C_DIR)"
$(addprefix $(MD4C_DIR)/,md4c.h entity.c entity.h): | $(MD4C_DIR)/md4c.c ;

$(BUILD):
	mkdir -p "$@"

$(BUILD)/amdt.o: src/amdt.c include/amdt.h $(MD4C_DIR)/md4c.h $(MD4C_DIR)/entity.h | $(BUILD) check-deps
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_layout.o: src/amdt_layout.c include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_selection.o: src/amdt_selection.c include/amdt_selection.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_display.o: src/amdt_display.c include/amdt_display.h include/amdt_selection.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_action.o: src/amdt_action.c include/amdt_action.h include/amdt_selection.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_viewer.o: src/amdt_viewer.c include/amdt_controller.h include/amdt_page.h include/amdt_action.h include/amdt_display.h include/amdt_selection.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_syntax.o: src/amdt_syntax.c include/amdt_syntax.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_textrows.o: src/amdt_textrows.c include/amdt_textrows.h include/amdt_pool.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_pool.o: src/amdt_pool.c include/amdt_pool.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_picture.o: src/amdt_picture.c include/amdt_picture.h include/amdt_action.h include/amdt_selection.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_layout.o $(BUILD)/amdt_display.o $(BUILD)/amdt_action.o $(BUILD)/amdt_viewer.o: include/amdt_picture.h
$(BUILD)/amdt_plain.o: include/amdt_picture.h include/amdt_action.h
$(BUILD)/amdt_plain.o: src/amdt_plain.c include/amdt_plain.h include/amdt_pool.h include/amdt_page.h include/amdt_textrows.h include/amdt_display.h include/amdt_action.h include/amdt_selection.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/md4c.o: $(MD4C_DIR)/md4c.c $(MD4C_DIR)/md4c.h | $(BUILD) check-deps
	$(CC) $(CPPFLAGS) $(CFLAGS) $(DEP_WARN) -c $< -o $@

$(BUILD)/entity.o: $(MD4C_DIR)/entity.c $(MD4C_DIR)/entity.h | $(BUILD) check-deps
	$(CC) $(CPPFLAGS) $(CFLAGS) $(DEP_WARN) -c $< -o $@

$(BUILD)/libamdt.a: $(OBJS)
	$(AR) rcs $@ $(OBJS)

$(BUILD)/amdt-dump: tools/amdt-dump.c $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/libamdt.a $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD)/test-amdt: tests/test_amdt.c $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/libamdt.a $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD)/test-layout: tests/test_layout.c $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/libamdt.a $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD)/test-interaction: tests/test_interaction.c $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/libamdt.a $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD)/test-display: tests/test_display.c $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/libamdt.a $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD)/amdt_fontinfo.o: src/amdt_fontinfo.c include/amdt_fontinfo.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/test-fontinfo: tests/test_fontinfo.c include/amdt_fontinfo.h $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/libamdt.a $(LDFLAGS) -o $@

$(BUILD)/test-textrows: tests/test_textrows.c include/amdt_textrows.h $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/libamdt.a $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD)/test-plain: tests/test_plain.c tests/notes.h include/amdt_plain.h include/amdt_controller.h $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/libamdt.a $(LDFLAGS) $(LDLIBS) -o $@

test: $(BUILD)/test-plain $(BUILD)/test-amdt $(BUILD)/test-layout $(BUILD)/test-interaction $(BUILD)/test-display $(BUILD)/test-textrows $(BUILD)/test-fontinfo $(BUILD)/amdt-dump
	$(BUILD)/test-fontinfo $(FONT_DIRS)
	$(BUILD)/test-amdt
	$(BUILD)/test-layout
	$(BUILD)/test-interaction
	$(BUILD)/test-display
	$(BUILD)/test-textrows
	$(BUILD)/test-plain tests/fixtures/render.md tests/fixtures/footnotes.md
	$(PYTHON) tests/test_dump.py $(BUILD)/amdt-dump

sanitize:
	$(MAKE) BUILD=$(BUILD)/sanitize MD4C_DIR="$(MD4C_DIR)" CFLAGS="-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined" LDFLAGS="-fsanitize=address,undefined" test

# Host-only conformance oracle. No HTML renderer is linked into libamdt.
.PHONY: conformance-deps check-conformance-deps test-conformance
conformance-deps:
	$(PYTHON) tools/fetch_specs.py --dir "$(SPEC_DIR)"

check-conformance-deps:
	$(PYTHON) tools/fetch_specs.py --check --dir "$(SPEC_DIR)"

$(BUILD)/md4c-reference: tools/md4c-reference.c $(SPEC_DIR)/md4c-html.c $(SPEC_DIR)/md4c-html.h $(BUILD)/md4c.o $(BUILD)/entity.o | $(BUILD) check-conformance-deps
	$(CC) $(CPPFLAGS) -I$(SPEC_DIR) $(CFLAGS) $(DEP_WARN) tools/md4c-reference.c $(SPEC_DIR)/md4c-html.c $(BUILD)/md4c.o $(BUILD)/entity.o $(LDFLAGS) $(LDLIBS) -o $@

test-conformance: check-conformance-deps $(BUILD)/amdt-dump $(BUILD)/md4c-reference $(BUILD)/test-display
	$(PYTHON) tests/test_conformance.py $(BUILD)/amdt-dump --spec-dir "$(SPEC_DIR)" --reference $(BUILD)/md4c-reference --display $(BUILD)/test-display --report $(BUILD)/conformance.json

clean:
	rm -f "$(BUILD)/.unibreak-version" "$(BUILD)/.sheenbidi-version" "$(BUILD)/sheenbidi-override/API/SBParagraph.c" "$(BUILD)/test-bidi-properties" "$(BUILD)/test-bidi-alloc" "$(BUILD)"/*.o "$(BUILD)"/*.a "$(BUILD)/amdt-dump" "$(BUILD)/test-amdt" "$(BUILD)/test-layout" "$(BUILD)/test-interaction" "$(BUILD)/test-display" "$(BUILD)/test-textrows" "$(BUILD)/test-plain" "$(BUILD)/test-fontinfo" "$(BUILD)/test-display-unicode" "$(BUILD)/test-bidi" "$(BUILD)/test-bidi-shape" "$(BUILD)/test-bidi-wrap" "$(BUILD)/test-bidi-geometry" "$(BUILD)/test-bidi-page" "$(BUILD)/test-bidi-literal" "$(BUILD)/test-bidi-viewer" "$(BUILD)/markdown-bidi-viewer.png" "$(BUILD)/markdown-bidi-literal.png" "$(BUILD)/markdown-bidi-unicode-literal.png" "$(BUILD)/markdown-bidi-page.png" "$(BUILD)/markdown-bidi-selection.png" "$(BUILD)/markdown-bidi-line.png" "$(BUILD)/markdown-bidi-wrap.png" "$(BUILD)/test-hb" "$(BUILD)/amdt-render" "$(BUILD)/test-cairo" "$(BUILD)/test-cairo-unicode" "$(BUILD)/amdt-render-unicode" "$(BUILD)/test-unicode" "$(BUILD)/test-linebreak" "$(BUILD)/test-itemize" "$(BUILD)/markdown-preview.png" "$(BUILD)/md4c-reference" "$(BUILD)/conformance.json"

# Optional host OpenType qualification; default build remains dependency-free
# except for the pinned MD4C sources. Override flags for alternative SDKs.
HB_CFLAGS ?= $(shell pkg-config --cflags harfbuzz)
HB_LIBS ?= $(shell pkg-config --libs harfbuzz)
HB_FONT_LATIN ?= /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
HB_FONT_BOLD ?= /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf
HB_FONT_CJK ?= /usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc
HB_FONT_INDIC ?= /usr/share/fonts/truetype/noto/NotoSansDevanagari-Regular.ttf
HB_FONT_EMOJI ?= /usr/share/fonts/truetype/noto/NotoColorEmoji.ttf

.PHONY: test-hb
$(BUILD)/amdt_hb.o: src/amdt_hb.c include/amdt_hb.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(HB_CFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/test-hb: tests/test_hb.c $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(HB_CFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(LDLIBS) -o $@

test-hb: $(BUILD)/test-hb
	$(BUILD)/test-hb "$(HB_FONT_LATIN)" "$(HB_FONT_BOLD)" "$(HB_FONT_CJK)" "$(HB_FONT_INDIC)" "$(HB_FONT_EMOJI)"

# Optional pinned Unicode segmentation adapter (no default core dependency).
# The Unicode 17 pin is the default; older pins remain explicit regression options.
UNIBREAK_VERSION ?= 8.0.1
UNIBREAK_BASELINE_DIR ?= build/deps/unibreak
ifeq ($(UNIBREAK_VERSION),6.1)
UNIBREAK_DIR ?= $(UNIBREAK_BASELINE_DIR)
else ifeq ($(UNIBREAK_VERSION),8.0.1)
UNIBREAK_DIR ?= build/deps/unibreak-8.0.1
else
$(error Unsupported UNIBREAK_VERSION $(UNIBREAK_VERSION))
endif
UNICODE_BREAKS ?= 0
UNIBREAK_NAMES = unibreakbase unibreakdef linebreak linebreakdata linebreakdef eastasianwidthdef emojidef graphemebreak
UNIBREAK_OBJS = $(addprefix $(BUILD)/ub-,$(addsuffix .o,$(UNIBREAK_NAMES)))
UNIBREAK_INPUTS = $(wildcard $(UNIBREAK_DIR)/*.h $(UNIBREAK_DIR)/*.c)
UNICODE_OBJS = $(BUILD)/amdt_unicode.o $(UNIBREAK_OBJS)

.PHONY: unicode-deps check-unicode-deps test-unicode
unicode-deps:
	$(PYTHON) tools/fetch_unibreak.py --version "$(UNIBREAK_VERSION)" --dir "$(UNIBREAK_DIR)"
ifeq ($(UNIBREAK_VERSION),8.0.1)
	# Historical corpus for cross-version tests (not linked into the renderer).
	$(PYTHON) tools/fetch_unibreak.py --version 6.1 --dir "$(UNIBREAK_BASELINE_DIR)"
endif

check-unicode-deps: | $(BUILD)
	$(PYTHON) tools/fetch_unibreak.py --version "$(UNIBREAK_VERSION)" --check --dir "$(UNIBREAK_DIR)"
	@if test -f "$(BUILD)/.unibreak-version"; then \
	  test "$$(cat "$(BUILD)/.unibreak-version")" = "$(UNIBREAK_VERSION)" || { echo "Use a separate BUILD directory for each libunibreak revision" >&2; exit 1; }; \
	else \
	  if test "$(UNIBREAK_VERSION)" != 6.1 && { test -e "$(BUILD)/amdt_unicode.o" || test -e "$(BUILD)/ub-linebreak.o"; }; then \
	    echo "Use a fresh BUILD directory for libunibreak 8.0.1" >&2; exit 1; fi; \
	  printf '%s\n' "$(UNIBREAK_VERSION)" > "$(BUILD)/.unibreak-version"; \
	fi

$(BUILD)/ub-%.o: $(UNIBREAK_DIR)/%.c $(UNIBREAK_INPUTS) | $(BUILD) check-unicode-deps
	$(CC) $(CPPFLAGS) -I$(UNIBREAK_DIR) $(CFLAGS) $(DEP_WARN) -c $< -o $@

$(BUILD)/amdt_unicode.o: src/amdt_unicode.c include/amdt_unicode.h include/amdt.h $(UNIBREAK_INPUTS) | $(BUILD) check-unicode-deps
	$(CC) $(CPPFLAGS) -I$(UNIBREAK_DIR) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/test-unicode: tests/test_unicode.c $(UNICODE_OBJS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(UNICODE_OBJS) $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD)/amdt_display_unicode.o: src/amdt_display_unicode.c include/amdt_display_unicode.h include/amdt_display.h include/amdt_unicode.h include/amdt_selection.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/test-display-unicode: tests/test_display_unicode.c $(BUILD)/amdt_display_unicode.o $(UNICODE_OBJS) $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/amdt_display_unicode.o $(UNICODE_OBJS) $(BUILD)/libamdt.a $(LDFLAGS) $(LDLIBS) -o $@

test-unicode: $(BUILD)/test-unicode $(BUILD)/test-display-unicode
ifeq ($(UNIBREAK_VERSION),8.0.1)
	$(PYTHON) tools/fetch_unibreak.py --version 6.1 --dir "$(UNIBREAK_BASELINE_DIR)" --check
	$(BUILD)/test-unicode "$(UNIBREAK_DIR)/GraphemeBreakTest.txt" --candidate-17
	$(BUILD)/test-unicode "$(UNIBREAK_BASELINE_DIR)/GraphemeBreakTest.txt" --candidate-15.1
else
	$(BUILD)/test-unicode "$(UNIBREAK_DIR)/GraphemeBreakTest.txt"
endif
	$(BUILD)/test-display-unicode

.PHONY: test-itemize
$(BUILD)/amdt_itemize.o: src/amdt_itemize.c include/amdt_itemize.h include/amdt_unicode.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(HB_CFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/test-itemize: tests/test_itemize.c $(BUILD)/amdt_itemize.o $(UNICODE_OBJS)
	$(CC) $(CPPFLAGS) $(HB_CFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/amdt_itemize.o $(UNICODE_OBJS) $(LDFLAGS) $(HB_LIBS) $(LDLIBS) -o $@

test-itemize: $(BUILD)/test-itemize
	$(BUILD)/test-itemize

ifeq ($(UNICODE_BREAKS),1)
CAIRO_UNICODE_FLAGS = -DAMDT_WITH_UNIBREAK=1
CAIRO_UNICODE_OBJS = $(UNICODE_OBJS) $(BUILD)/amdt_itemize.o
CAIRO_OBJ = $(BUILD)/amdt_cairo_unicode.o
CAIRO_TEST = $(BUILD)/test-cairo-unicode
CAIRO_RENDER = $(BUILD)/amdt-render-unicode
else
CAIRO_OBJ = $(BUILD)/amdt_cairo.o
CAIRO_TEST = $(BUILD)/test-cairo
CAIRO_RENDER = $(BUILD)/amdt-render
endif

# Optional serialized image renderer. Core and HarfBuzz-only targets unchanged.
CAIRO_CFLAGS ?= $(shell pkg-config --cflags cairo freetype2)
CAIRO_LIBS ?= $(shell pkg-config --libs cairo freetype2)
CAIRO_FONT_DIR ?= /usr/share/fonts/truetype/dejavu

.PHONY: test-cairo render-demo
$(CAIRO_OBJ): src/amdt_cairo.c include/amdt_cairo.h include/amdt_unicode.h include/amdt_itemize.h include/amdt_action.h include/amdt_selection.h include/amdt_syntax.h include/amdt_hb.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(HB_CFLAGS) $(CAIRO_CFLAGS) $(CAIRO_UNICODE_FLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(CAIRO_RENDER): tools/amdt-render.c tools/host_fonts.h $(CAIRO_OBJ) $(CAIRO_UNICODE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CAIRO_CFLAGS) $(CFLAGS) $(CORE_WARN) $< $(CAIRO_OBJ) $(CAIRO_UNICODE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(CAIRO_LIBS) $(LDLIBS) -o $@

render-demo: $(CAIRO_RENDER)
	$(CAIRO_RENDER) tests/fixtures/render.md $(BUILD)/markdown-preview.png 620 "$(CAIRO_FONT_DIR)"

$(BUILD)/amdt_viewer_cairo.o: src/amdt_viewer_cairo.c include/amdt_viewer.h include/amdt_cairo.h include/amdt_action.h include/amdt_selection.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(CAIRO_TEST): tests/test_cairo.c include/amdt_viewer.h $(BUILD)/amdt_viewer_cairo.o tools/host_fonts.h $(CAIRO_OBJ) $(CAIRO_UNICODE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CAIRO_CFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/amdt_viewer_cairo.o $(CAIRO_OBJ) $(CAIRO_UNICODE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(CAIRO_LIBS) $(LDLIBS) -o $@

test-cairo: $(CAIRO_TEST)
	$(CAIRO_TEST) "$(CAIRO_FONT_DIR)" "$(HB_FONT_CJK)" "$(HB_FONT_INDIC)"

# Optional pinned Unicode bidi provider. No dependency in the default core.
SHEENBIDI_VERSION ?= 3.0.0
SHEENBIDI_BASELINE_DIR ?= build/deps/sheenbidi
ifeq ($(SHEENBIDI_VERSION),2.7)
SHEENBIDI_DIR ?= $(SHEENBIDI_BASELINE_DIR)
BIDI_INCLUDES = -I$(SHEENBIDI_DIR)/Headers
else ifeq ($(SHEENBIDI_VERSION),3.0.0)
SHEENBIDI_DIR ?= build/deps/sheenbidi-3.0.0
BIDI_INCLUDES = -I$(SHEENBIDI_DIR)/Headers/SheenBidi -I$(SHEENBIDI_DIR)/Headers
BIDI_OVERRIDE = $(BUILD)/sheenbidi-override/API/SBParagraph.c
BIDI_PROVIDER_FLAGS = -I$(BUILD)/sheenbidi-override -I$(SHEENBIDI_DIR)/Source -I$(SHEENBIDI_DIR)/Source/API -DSB_CONFIG_DISABLE_SCRATCH_MEMORY
else
$(error Unsupported SHEENBIDI_VERSION $(SHEENBIDI_VERSION))
endif
BIDI_INPUTS = $(wildcard $(SHEENBIDI_DIR)/Headers/*.h $(SHEENBIDI_DIR)/Headers/SheenBidi/*.h $(SHEENBIDI_DIR)/Source/*.h $(SHEENBIDI_DIR)/Source/*.c $(SHEENBIDI_DIR)/Source/*/*.h $(SHEENBIDI_DIR)/Source/*/*.c)
# BIDI=0: left-to-right text only, without SheenBidi. Needs a BUILD of its own.
BIDI ?= 1
ifeq ($(BIDI),0)
CPPFLAGS += -DAMDT_WITHOUT_BIDI=1
BIDI_OBJS = $(BUILD)/amdt_bidi.o
else
BIDI_OBJS = $(BUILD)/amdt_bidi.o $(BUILD)/sheenbidi.o
endif

.PHONY: bidi-deps check-bidi-deps test-bidi test-bidi-properties test-bidi-alloc
bidi-deps:
	$(PYTHON) tools/fetch_sheenbidi.py --version "$(SHEENBIDI_VERSION)" --dir "$(SHEENBIDI_DIR)"
ifeq ($(SHEENBIDI_VERSION),3.0.0)
	# Historical corpora for cross-version tests (not linked into the renderer).
	$(PYTHON) tools/fetch_sheenbidi.py --version 2.7 --dir "$(SHEENBIDI_BASELINE_DIR)"
endif

check-bidi-deps: | $(BUILD)
	$(PYTHON) tools/fetch_sheenbidi.py --version "$(SHEENBIDI_VERSION)" --check --dir "$(SHEENBIDI_DIR)"
	@if test -f "$(BUILD)/.sheenbidi-version"; then \
	  test "$$(cat "$(BUILD)/.sheenbidi-version")" = "$(SHEENBIDI_VERSION)" || { echo "Use a separate BUILD directory for each SheenBidi revision" >&2; exit 1; }; \
	else \
	  if test "$(SHEENBIDI_VERSION)" != 2.7 && { test -e "$(BUILD)/amdt_bidi.o" || test -e "$(BUILD)/sheenbidi.o"; }; then \
	    echo "Use a fresh BUILD directory for SheenBidi 3.0.0" >&2; exit 1; fi; \
	  printf '%s\n' "$(SHEENBIDI_VERSION)" > "$(BUILD)/.sheenbidi-version"; \
	fi
ifeq ($(SHEENBIDI_VERSION),3.0.0)
	@if test -f "$(BIDI_OVERRIDE)"; then $(PYTHON) tools/prepare_sheenbidi3.py --check "$(SHEENBIDI_DIR)/Source/API/SBParagraph.c" "$(BIDI_OVERRIDE)"; fi
endif

ifeq ($(SHEENBIDI_VERSION),3.0.0)
$(BIDI_OVERRIDE): $(SHEENBIDI_DIR)/Source/API/SBParagraph.c tools/prepare_sheenbidi3.py | check-bidi-deps
	$(PYTHON) tools/prepare_sheenbidi3.py "$<" "$@"
endif

$(BUILD)/sheenbidi.o: $(SHEENBIDI_DIR)/Source/SheenBidi.c $(BIDI_INPUTS) $(BIDI_OVERRIDE) | $(BUILD) check-bidi-deps
	$(CC) $(CPPFLAGS) $(BIDI_INCLUDES) $(BIDI_PROVIDER_FLAGS) -DSB_CONFIG_UNITY $(CFLAGS) $(DEP_WARN) -c $< -o $@

ifeq ($(BIDI),0)
$(BUILD)/amdt_bidi.o: src/amdt_bidi.c include/amdt_bidi.h include/amdt_display.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@
else
$(BUILD)/amdt_bidi.o: src/amdt_bidi.c include/amdt_bidi.h include/amdt_display.h $(BIDI_INPUTS) | $(BUILD) check-bidi-deps
	$(CC) $(CPPFLAGS) $(BIDI_INCLUDES) $(CFLAGS) $(CORE_WARN) -c $< -o $@
endif

$(BUILD)/test-bidi: tests/test_bidi.c $(BIDI_OBJS) $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(BIDI_INCLUDES) $(CFLAGS) $(CORE_WARN) $< $(BIDI_OBJS) $(BUILD)/libamdt.a $(LDFLAGS) $(LDLIBS) -o $@

test-bidi: $(BUILD)/test-bidi
	$(BUILD)/test-bidi "$(SHEENBIDI_DIR)/Tools/Unicode/BidiCharacterTest.txt"
ifeq ($(SHEENBIDI_VERSION),3.0.0)
	$(PYTHON) tools/fetch_sheenbidi.py --version 2.7 --dir "$(SHEENBIDI_BASELINE_DIR)" --check
	$(BUILD)/test-bidi "$(SHEENBIDI_BASELINE_DIR)/Tools/Unicode/BidiCharacterTest.txt"
endif

$(BUILD)/test-bidi-properties: tests/test_bidi_properties.c $(BUILD)/sheenbidi.o
	$(CC) $(CPPFLAGS) $(BIDI_INCLUDES) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/sheenbidi.o $(LDFLAGS) $(LDLIBS) -o $@

test-bidi-properties: $(BUILD)/test-bidi-properties
ifeq ($(SHEENBIDI_VERSION),3.0.0)
	$(PYTHON) tools/fetch_sheenbidi.py --version 2.7 --dir "$(SHEENBIDI_BASELINE_DIR)" --check
	$(BUILD)/test-bidi-properties "$(SHEENBIDI_DIR)/Tools/Unicode/DerivedBidiClass.txt" "$(SHEENBIDI_BASELINE_DIR)/Tools/Unicode/DerivedBidiClass.txt"
else
	$(BUILD)/test-bidi-properties "$(SHEENBIDI_DIR)/Tools/Unicode/DerivedBidiClass.txt" --known tests/bidi-properties-2.7-known.txt
endif

ifeq ($(SHEENBIDI_VERSION),3.0.0)
$(BUILD)/test-bidi-alloc: tests/test_bidi_alloc.c $(BIDI_OBJS) $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(BIDI_INCLUDES) $(CFLAGS) $(CORE_WARN) $< $(BIDI_OBJS) $(BUILD)/libamdt.a $(LDFLAGS) $(LDLIBS) -o $@

test-bidi-alloc: $(BUILD)/test-bidi-alloc
	$(BUILD)/test-bidi-alloc
else
test-bidi-alloc:
	@echo "Allocator injection requires SHEENBIDI_VERSION=3.0.0"; exit 1
endif

# Additional hash-pinned official corpora; no new runtime dependency.
UCD_CORPUS_DIR ?= build/deps/ucd-15.1
UCD_SOURCE_DIR ?=
.PHONY: unicode-corpus-deps check-unicode-corpus-deps test-unicode-conformance test-bidi-class test-linebreak
unicode-corpus-deps:
	$(PYTHON) tools/fetch_unicode_corpora.py --dir "$(UCD_CORPUS_DIR)" $(if $(UCD_SOURCE_DIR),--source-dir "$(UCD_SOURCE_DIR)")

check-unicode-corpus-deps:
	$(PYTHON) tools/fetch_unicode_corpora.py --dir "$(UCD_CORPUS_DIR)" --check

test-bidi-class: $(BUILD)/test-bidi check-unicode-corpus-deps
	$(BUILD)/test-bidi --classes "$(UCD_CORPUS_DIR)/BidiTest.txt"
ifeq ($(SHEENBIDI_VERSION),3.0.0)
	$(BUILD)/test-bidi --classes "$(SHEENBIDI_DIR)/Tools/Unicode/BidiTest.txt"
endif

$(BUILD)/test-linebreak: tests/test_linebreak.c $(UNICODE_OBJS)
	$(CC) $(CPPFLAGS) -I$(UNIBREAK_DIR) $(CFLAGS) $(CORE_WARN) $< $(UNICODE_OBJS) $(LDFLAGS) $(LDLIBS) -o $@

test-linebreak: $(BUILD)/test-linebreak check-unicode-corpus-deps
ifeq ($(UNIBREAK_VERSION),8.0.1)
	$(BUILD)/test-linebreak "$(UCD_CORPUS_DIR)/LineBreakTest.txt" tests/linebreak-8.0.1-15.1-known.txt --candidate-15.1
	$(BUILD)/test-linebreak "$(UNIBREAK_DIR)/LineBreakTest.txt" tests/linebreak-8.0.1-17-known.txt --candidate-17
else
	$(BUILD)/test-linebreak "$(UCD_CORPUS_DIR)/LineBreakTest.txt" tests/linebreak-15.1-known.txt
endif

test-unicode-conformance: test-bidi test-bidi-class test-bidi-properties test-unicode test-linebreak
ifeq ($(SHEENBIDI_VERSION),3.0.0)
test-unicode-conformance: test-bidi-alloc
endif

# Experimental directed line shaping + Cairo raster proof (not page layout).
BIDI_SHAPE_OBJS = $(BUILD)/amdt_bidi_geometry.o $(BUILD)/amdt_bidi_wrap.o $(BUILD)/amdt_bidi_shape.o $(BIDI_OBJS) $(UNICODE_OBJS) $(BUILD)/amdt_display_unicode.o
.PHONY: test-bidi-shape
$(BUILD)/amdt_bidi_geometry.o: src/amdt_bidi_geometry.c include/amdt_bidi_geometry.h include/amdt_bidi_wrap.h include/amdt_bidi_shape.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_bidi_wrap.o: src/amdt_bidi_wrap.c include/amdt_bidi_wrap.h include/amdt_bidi_shape.h include/amdt_hb.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_bidi_shape.o: src/amdt_bidi_shape.c include/amdt_bidi_shape.h include/amdt_bidi.h include/amdt_display_unicode.h include/amdt_hb.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(HB_CFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_cairo_bidi.o: src/amdt_cairo.c src/amdt_cairo_bidi_internal.h include/amdt_unicode.h include/amdt_cairo.h include/amdt_cairo_bidi.h include/amdt_bidi_geometry.h include/amdt_bidi_wrap.h include/amdt_bidi_shape.h include/amdt_hb.h include/amdt_action.h include/amdt_selection.h include/amdt_syntax.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(HB_CFLAGS) $(CAIRO_CFLAGS) -DAMDT_WITH_BIDI_SHAPING=1 $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/test-bidi-shape: tests/test_bidi_shape.c tools/host_fonts.h $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(CAIRO_LIBS) $(LDLIBS) -o $@

test-bidi-shape: $(BUILD)/test-bidi-shape
	$(BUILD)/test-bidi-shape "$(CAIRO_FONT_DIR)" "$(HB_FONT_CJK)" "$(BUILD)/markdown-bidi-line.png"

.PHONY: test-bidi-wrap
$(BUILD)/test-bidi-wrap: tests/test_bidi_wrap.c tools/host_fonts.h $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(CAIRO_LIBS) $(LDLIBS) -o $@

test-bidi-wrap: $(BUILD)/test-bidi-wrap
	$(BUILD)/test-bidi-wrap "$(CAIRO_FONT_DIR)" "$(HB_FONT_CJK)" "$(BUILD)/markdown-bidi-wrap.png"

.PHONY: test-bidi-geometry
$(BUILD)/test-bidi-geometry: tests/test_bidi_geometry.c tools/host_fonts.h $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(CAIRO_LIBS) $(LDLIBS) -o $@

test-bidi-geometry: $(BUILD)/test-bidi-geometry
	$(BUILD)/test-bidi-geometry "$(CAIRO_FONT_DIR)" "$(HB_FONT_CJK)" "$(BUILD)/markdown-bidi-selection.png"

.PHONY: test-bidi-page
$(BUILD)/amdt_cairo_bidi_page.o: src/amdt_cairo_bidi_page.c src/amdt_cairo_bidi_internal.h include/amdt_cairo_bidi_page.h include/amdt_cairo_bidi.h include/amdt_bidi_geometry.h include/amdt_bidi_wrap.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CAIRO_CFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/test-bidi-page: tests/test_bidi_page.c tools/host_fonts.h $(BUILD)/amdt_cairo_bidi_page.o $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/amdt_cairo_bidi_page.o $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(CAIRO_LIBS) $(LDLIBS) -o $@

test-bidi-page: $(BUILD)/test-bidi-page
	$(BUILD)/test-bidi-page "$(CAIRO_FONT_DIR)" "$(BUILD)/markdown-bidi-page.png"

.PHONY: test-bidi-literal
$(BUILD)/test-bidi-literal: tests/test_bidi_literal.c tools/host_fonts.h $(BUILD)/amdt_cairo_bidi_page.o $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/amdt_cairo_bidi_page.o $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(CAIRO_LIBS) $(LDLIBS) -o $@

test-bidi-literal: $(BUILD)/test-bidi-literal
	$(BUILD)/test-bidi-literal "$(CAIRO_FONT_DIR)" "$(BUILD)/markdown-bidi-literal.png" "$(BUILD)/markdown-bidi-unicode-literal.png" "$(HB_FONT_CJK)"

$(BUILD)/amdt_viewer_bidi.o: src/amdt_viewer_cairo.c include/amdt_viewer.h include/amdt_viewer_bidi.h include/amdt_cairo_bidi_page.h include/amdt_cairo_bidi.h include/amdt_bidi_geometry.h | $(BUILD)
	$(CC) $(CPPFLAGS) -DAMDT_WITH_BIDI_SHAPING=1 $(CFLAGS) $(CORE_WARN) -c $< -o $@

.PHONY: test-bidi-viewer
$(BUILD)/test-bidi-viewer: tests/test_bidi_viewer.c tools/host_fonts.h $(BUILD)/amdt_viewer_bidi.o $(BUILD)/amdt_cairo_bidi_page.o $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/amdt_viewer_bidi.o $(BUILD)/amdt_cairo_bidi_page.o $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(CAIRO_LIBS) $(LDLIBS) -o $@

test-bidi-viewer: $(BUILD)/test-bidi-viewer
	$(BUILD)/test-bidi-viewer "$(CAIRO_FONT_DIR)" "$(BUILD)/markdown-bidi-viewer.png"

$(BUILD)/amdt_viewer_bidi.o $(BUILD)/amdt_cairo_bidi_page.o $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS): include/amdt_picture.h include/amdt_display.h
RICH_OBJS = $(BUILD)/amdt_viewer_bidi.o $(BUILD)/amdt_cairo_bidi_page.o $(BUILD)/amdt_cairo_bidi.o $(BIDI_SHAPE_OBJS) $(BUILD)/amdt_hb.o
$(BUILD)/page-hash: tests/page_hash.c tools/host_fonts.h $(RICH_OBJS) $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(RICH_OBJS) $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(CAIRO_LIBS) $(LDLIBS) -o $@
# only in a build with BIDI=0
$(BUILD)/test-ltr: tests/test_ltr.c tools/host_fonts.h $(RICH_OBJS) $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) $< $(RICH_OBJS) $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(CAIRO_LIBS) $(LDLIBS) -o $@

# Everything the native class links besides the core library.
$(BUILD)/libamdt-view.a: $(RICH_OBJS)
	rm -f $@
	$(AR) rcs $@ $^

# Every object follows every header of the project: a stale object is worse
# than compiling a file too many.
$(patsubst src/%.c,$(BUILD)/%.o,$(wildcard src/*.c)) $(BUILD)/amdt_display_unicode.o \
$(BUILD)/amdt_cairo_unicode.o $(BUILD)/amdt_cairo_bidi.o $(BUILD)/amdt_viewer_bidi.o: $(wildcard include/*.h src/*.h)
