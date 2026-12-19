# markdown.datatype for AROS, built outside the AROS tree.
# From the repository root: make -f native/Makefile PAIR=... GENMODULE=... CREATEDTDESC=...
PAIR ?= $(shell realpath -e $(HOME)/aros-sdk/hosted-x86_64/current)
AROS_TOOLS ?= $(HOME)/aros-build-sdk-37ec9a9/bin/linux-x86_64/tools
GENMODULE ?= $(AROS_TOOLS)/genmodule
CREATEDTDESC ?= $(AROS_TOOLS)/createdtdesc
PREFIX ?= $(PAIR)/bin/x86_64-aros-
BUILD ?= build/aros
OUT = $(BUILD)/native
CC = $(PREFIX)gcc
NATIVE_CFLAGS = -std=gnu11 -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-pointer-sign -Iinclude -Inative -I$(OUT)
CORE = $(BUILD)/libamdt.a

.PHONY: all core
all: $(OUT)/markdown.datatype $(OUT)/Markdown

core:
	$(MAKE) BUILD=$(BUILD) CC="$(CC)" AR="$(PREFIX)ar" $(CORE)
$(CORE): core

$(OUT)/.generated: native/markdown.conf $(GENMODULE)
	mkdir -p $(OUT)
	$(GENMODULE) -c native/markdown.conf -d $(OUT) writelibdefs markdown datatype
	$(GENMODULE) -c native/markdown.conf -d $(OUT) writefiles markdown datatype
	touch $@

$(OUT)/start.o $(OUT)/end.o: $(OUT)/%.o: $(OUT)/.generated native/markdown_intern.h
	$(CC) $(NATIVE_CFLAGS) -Wno-unused -include markdown_libdefs.h -c $(OUT)/markdown_$*.c -o $@

$(OUT)/markdownclass.o: native/markdownclass.c native/markdown_intern.h include/amdt_textrows.h $(OUT)/.generated
	$(CC) $(NATIVE_CFLAGS) -Werror -c $< -o $@

$(OUT)/memory.o: native/memory.c | $(OUT)/.generated
	$(CC) $(NATIVE_CFLAGS) -fno-builtin -Werror -c $< -o $@

$(OUT)/markdown.datatype: $(OUT)/start.o $(OUT)/markdownclass.o $(OUT)/memory.o $(CORE) $(OUT)/end.o
	$(CC) -nostartfiles -static $(OUT)/start.o $(OUT)/markdownclass.o $(OUT)/memory.o $(CORE) $(OUT)/end.o -Wl,-Map,$@.map -o $@

$(OUT)/Markdown: native/Markdown.dtd $(CREATEDTDESC)
	mkdir -p $(OUT)
	cd $(OUT) && $(CREATEDTDESC) $(abspath $<)
