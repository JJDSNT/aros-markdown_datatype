# Portable C99 core. No AROS SDK, graphics backend or system-specific calls.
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
OBJS = $(BUILD)/amdt.o $(BUILD)/amdt_layout.o $(BUILD)/amdt_selection.o $(BUILD)/amdt_action.o $(BUILD)/amdt_syntax.o $(BUILD)/md4c.o $(BUILD)/entity.o

.PHONY: all deps check-deps test sanitize clean
all: $(BUILD)/libamdt.a $(BUILD)/amdt-dump

deps:
	$(PYTHON) tools/fetch_md4c.py --dir "$(MD4C_DIR)"

check-deps:
	$(PYTHON) tools/fetch_md4c.py --check --dir "$(MD4C_DIR)"

$(BUILD):
	mkdir -p "$@"

$(BUILD)/amdt.o: src/amdt.c include/amdt.h $(MD4C_DIR)/md4c.h $(MD4C_DIR)/entity.h | $(BUILD) check-deps
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_layout.o: src/amdt_layout.c include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_selection.o: src/amdt_selection.c include/amdt_selection.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_action.o: src/amdt_action.c include/amdt_action.h include/amdt_selection.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt_syntax.o: src/amdt_syntax.c include/amdt_syntax.h include/amdt.h | $(BUILD)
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

test: $(BUILD)/test-amdt $(BUILD)/test-layout $(BUILD)/test-interaction $(BUILD)/amdt-dump
	$(BUILD)/test-amdt
	$(BUILD)/test-layout
	$(BUILD)/test-interaction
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

test-conformance: check-conformance-deps $(BUILD)/amdt-dump $(BUILD)/md4c-reference
	$(PYTHON) tests/test_conformance.py $(BUILD)/amdt-dump --spec-dir "$(SPEC_DIR)" --reference $(BUILD)/md4c-reference --report $(BUILD)/conformance.json

clean:
	rm -f "$(BUILD)"/*.o "$(BUILD)"/*.a "$(BUILD)/amdt-dump" "$(BUILD)/test-amdt" "$(BUILD)/test-layout" "$(BUILD)/test-interaction" "$(BUILD)/test-hb" "$(BUILD)/amdt-render" "$(BUILD)/test-cairo" "$(BUILD)/markdown-preview.png" "$(BUILD)/md4c-reference" "$(BUILD)/conformance.json"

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

# Optional serialized image renderer. Core and HarfBuzz-only targets unchanged.
CAIRO_CFLAGS ?= $(shell pkg-config --cflags cairo freetype2)
CAIRO_LIBS ?= $(shell pkg-config --libs cairo freetype2)
CAIRO_FONT_DIR ?= /usr/share/fonts/truetype/dejavu

.PHONY: test-cairo render-demo
$(BUILD)/amdt_cairo.o: src/amdt_cairo.c include/amdt_cairo.h include/amdt_action.h include/amdt_selection.h include/amdt_syntax.h include/amdt_hb.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(HB_CFLAGS) $(CAIRO_CFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/amdt-render: tools/amdt-render.c tools/host_fonts.h $(BUILD)/amdt_cairo.o $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CAIRO_CFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/amdt_cairo.o $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(CAIRO_LIBS) $(LDLIBS) -o $@

render-demo: $(BUILD)/amdt-render
	$(BUILD)/amdt-render tests/fixtures/render.md $(BUILD)/markdown-preview.png 620 "$(CAIRO_FONT_DIR)"

$(BUILD)/amdt_viewer.o: src/amdt_viewer.c include/amdt_viewer.h include/amdt_cairo.h include/amdt_action.h include/amdt_selection.h include/amdt_layout.h include/amdt.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE_WARN) -c $< -o $@

$(BUILD)/test-cairo: tests/test_cairo.c include/amdt_viewer.h $(BUILD)/amdt_viewer.o tools/host_fonts.h $(BUILD)/amdt_cairo.o $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a
	$(CC) $(CPPFLAGS) $(CAIRO_CFLAGS) $(CFLAGS) $(CORE_WARN) $< $(BUILD)/amdt_viewer.o $(BUILD)/amdt_cairo.o $(BUILD)/amdt_hb.o $(BUILD)/libamdt.a $(LDFLAGS) $(HB_LIBS) $(CAIRO_LIBS) $(LDLIBS) -o $@

test-cairo: $(BUILD)/test-cairo
	$(BUILD)/test-cairo "$(CAIRO_FONT_DIR)" "$(HB_FONT_CJK)" "$(HB_FONT_INDIC)"
