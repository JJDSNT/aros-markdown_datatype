# markdown.datatype for AROS, built outside the AROS tree.
# `make datatype` in the repository root calls this with all that it needs, after
# `make setup` has chosen an AROS (docs/build.md). By hand, from that root:
#   make -f native/Makefile PROFILE=... PAIR=... AROS_TOOLS=...
#   PAIR        bin/<cpu>-aros-gcc and the others, guest/ the AROS system
#   AROS_TOOLS  AROS's host tools genmodule and createdtdesc
PAIR ?= $(or $(realpath build/pair),$(realpath $(HOME)/aros-sdk/hosted-x86_64/current))
ifeq ($(PAIR),)
$(error No AROS chosen: make setup AROS_BUILD=dir)
endif
AROS_TOOLS ?= $(or $(realpath $(PAIR)/tools),$(realpath build/pair/tools))
ifeq ($(AROS_TOOLS)$(GENMODULE),)
$(error AROS's genmodule and createdtdesc are needed: make setup AROS_BUILD=dir, or AROS_TOOLS=dir)
endif
GENMODULE ?= $(AROS_TOOLS)/genmodule
CREATEDTDESC ?= $(AROS_TOOLS)/createdtdesc
PREFIX ?= $(patsubst %gcc,%,$(firstword $(wildcard $(PAIR)/bin/*-aros-gcc)))
BUILD ?= build/aros
# Another module name and defines give the fault test variant (tests/aros/run.sh).
MODULE ?= markdown
DESCRIPTOR ?= native/Markdown.dtd
MODULE_DEFS ?=
# What the class can show, chosen here and never at run time:
#   native  the view of gfxview.c, on graphics.library and system fonts
#   cairo   the rich view, for left-to-right text
#   bidi    the rich view, for text of both directions
PROFILE ?= bidi
# Each falls back to the text of text.datatype.
ifeq ($(filter native cairo bidi,$(PROFILE)),)
$(error PROFILE is native, cairo or bidi, not "$(PROFILE)")
endif
OUT = $(BUILD)/$(PROFILE)/$(MODULE)
# The graphics libraries of native/ports/build.sh, and the renderer's objects.
PORTS ?= $(CURDIR)/build/ports/aros
RENDER ?= build/render-aros$(if $(filter cairo,$(PROFILE)),-cairo)
PORTS_CONFIG = PKG_CONFIG_LIBDIR=$(PORTS)/lib/pkgconfig pkg-config
ifeq ($(PROFILE),native)
PROFILE_CFLAGS =
PROFILE_LIBS = -lstdc
VIEW =
VIEW_OBJECTS = $(OUT)/gfxview.o
else
PORTS_CFLAGS := $(shell $(PORTS_CONFIG) --cflags cairo freetype2 harfbuzz)
# What native/libc.c replaces must not be linked; it says why.
NOT_IN_A_CLASS = posixc stdcio stdc++ png z
PORTS_LIBS := $(filter-out $(NOT_IN_A_CLASS:%=-l%), \
	$(shell $(PORTS_CONFIG) --static --libs harfbuzz cairo freetype2)) -lstdc
PROFILE_CFLAGS = $(PORTS_CFLAGS)
PROFILE_LIBS = $(PORTS_LIBS)
VIEW = $(RENDER)/libamdt-view.a
VIEW_OBJECTS = $(OUT)/view.o $(OUT)/libc.o $(OUT)/atomics.o
endif
CC = $(PREFIX)gcc
NATIVE_CFLAGS = -std=gnu11 -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-pointer-sign -Iinclude -Inative -I$(OUT) $(MODULE_DEFS)
CORE = $(BUILD)/libamdt.a

.PHONY: all core renderer
all: $(OUT)/$(MODULE).datatype $(OUT)/.descriptor

core:
	$(MAKE) BUILD=$(BUILD) CC="$(CC)" AR="$(PREFIX)ar" $(CORE)
$(CORE): core
renderer:
	$(MAKE) BUILD=$(RENDER) BIDI=$(if $(filter bidi,$(PROFILE)),1,0) CC="$(CC)" AR="$(PREFIX)ar" HB_CFLAGS="$(PORTS_CFLAGS)" HB_LIBS= CAIRO_CFLAGS="$(PORTS_CFLAGS)" CAIRO_LIBS= $(VIEW)
ifneq ($(VIEW),)
$(VIEW): renderer
endif

$(OUT)/.generated: native/markdown.conf $(GENMODULE)
	mkdir -p $(OUT)
	$(GENMODULE) -c native/markdown.conf -d $(OUT) writelibdefs $(MODULE) datatype
	$(GENMODULE) -c native/markdown.conf -d $(OUT) writefiles $(MODULE) datatype
	touch $@

# The class has the size that start.o was compiled with.
$(OUT)/start.o $(OUT)/end.o: $(OUT)/%.o: $(OUT)/.generated $(wildcard native/*.h include/*.h)
	$(CC) $(NATIVE_CFLAGS) -Wno-unused -include $(MODULE)_libdefs.h -c $(OUT)/$(MODULE)_$*.c -o $@

$(OUT)/markdownclass.o $(OUT)/view.o $(OUT)/gfxview.o $(OUT)/clip.o $(OUT)/link.o $(OUT)/search.o $(OUT)/document.o $(OUT)/picture.o $(OUT)/libc.o $(OUT)/atomics.o: $(OUT)/%.o: native/%.c $(wildcard native/*.h include/*.h) $(OUT)/.generated
	$(CC) $(NATIVE_CFLAGS) $(PROFILE_CFLAGS) -Werror -c $< -o $@

$(OUT)/memory.o: native/memory.c native/memory_faults.h | $(OUT)/.generated
	$(CC) $(NATIVE_CFLAGS) -fno-builtin -Werror -c $< -o $@

OBJECTS = $(OUT)/start.o $(OUT)/markdownclass.o $(OUT)/clip.o $(OUT)/link.o $(OUT)/search.o $(OUT)/document.o $(OUT)/picture.o $(VIEW_OBJECTS) $(OUT)/memory.o
$(OUT)/$(MODULE).datatype: $(OBJECTS) $(VIEW) $(CORE) $(OUT)/end.o
	$(CC) -nostartfiles -static $(OBJECTS) $(VIEW) $(CORE) $(PROFILE_LIBS) $(OUT)/end.o -Wl,-Map,$@.map -o $@.debug
	@! grep -E 'lib(posixc|stdcio|stdc\+\+|png|z)\.a\(' $@.map || { echo "$@: see native/libc.c" >&2; rm $@.debug; exit 1; }
	$(PREFIX)strip --strip-unneeded -o $@ $@.debug

$(OUT)/.descriptor: $(DESCRIPTOR) $(CREATEDTDESC)
	mkdir -p $(OUT)
	cd $(OUT) && $(CREATEDTDESC) $(abspath $<)
	touch $@
