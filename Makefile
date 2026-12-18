# Portable C99 core. No AROS SDK, graphics backend or system-specific calls.
CC ?= cc
AR ?= ar
PYTHON ?= python3
MD4C_DIR ?= build/deps/md4c
BUILD ?= build
CPPFLAGS += -Iinclude -I$(MD4C_DIR) -DMD4C_USE_UTF8
CFLAGS ?= -O2 -g
CORE_WARN = -std=c99 -Wall -Wextra -Wpedantic -Werror
DEP_WARN = -std=c99
OBJS = $(BUILD)/amdt.o $(BUILD)/amdt_layout.o $(BUILD)/md4c.o $(BUILD)/entity.o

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

test: $(BUILD)/test-amdt $(BUILD)/test-layout $(BUILD)/amdt-dump
	$(BUILD)/test-amdt
	$(BUILD)/test-layout
	$(PYTHON) tests/test_dump.py $(BUILD)/amdt-dump

sanitize:
	$(MAKE) BUILD=$(BUILD)/sanitize MD4C_DIR="$(MD4C_DIR)" CFLAGS="-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined" LDFLAGS="-fsanitize=address,undefined" test

clean:
	rm -f "$(BUILD)"/*.o "$(BUILD)"/*.a "$(BUILD)/amdt-dump" "$(BUILD)/test-amdt" "$(BUILD)/test-layout"
