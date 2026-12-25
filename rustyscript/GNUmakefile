# RustyScript shared library. SPDX-License-Identifier: MIT
.DEFAULT_GOAL := all
REPO_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
CC ?= cc
PREFIX ?= /usr
LIBDIR ?= $(if $(filter Darwin,$(shell uname -s)),$(PREFIX)/lib,$(PREFIX)/lib/$(shell $(CC) -dumpmachine))
INCLUDEDIR ?= $(PREFIX)/include
DESTDIR ?=
BUILD_DIR ?= $(REPO_ROOT)/build/script
VERSION ?= $(strip $(shell cat $(REPO_ROOT)/.version))
SOVERSION ?= 1
DARWIN_HOST := $(filter Darwin,$(shell uname -s))
AXE_BUILD_DIR ?= $(REPO_ROOT)/build
CFLAGS += -std=gnu2x -Wall -Wextra -Werror -pedantic
SOURCES := remote.pin.c rrscript.c runtime.c audio.logic.c control.graph.c patchbay.c script.block.c script.block.patch.c
OBJECTS := $(addprefix $(BUILD_DIR)/,$(SOURCES:.c=.o))
ifeq ($(MSYSTEM),UCRT64)
REAL_LIB := $(BUILD_DIR)/librustyscript.dll
SONAME := librustyscript.dll
IMPORT_LIB := $(BUILD_DIR)/librustyscript.dll.a
else ifeq ($(DARWIN_HOST),Darwin)
REAL_LIB := $(BUILD_DIR)/librustyscript.$(SOVERSION).dylib
SONAME := librustyscript.$(SOVERSION).dylib
else
REAL_LIB := $(BUILD_DIR)/librustyscript.so.$(SOVERSION).$(VERSION)
SONAME := librustyscript.so.$(SOVERSION)
endif
PC_FILE := $(BUILD_DIR)/librustyscript.pc
.PHONY: all test clean install uninstall
all: $(REAL_LIB) $(PC_FILE)
$(BUILD_DIR):
	mkdir -p $@
$(BUILD_DIR)/%.o: %.c rrscript.h runtime.h audio.logic.h control.graph.h patchbay.h script.block.h remote.pin.h signal.gate.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -fPIC -c $< -o $@
$(REAL_LIB): $(OBJECTS) GNUmakefile
ifeq ($(MSYSTEM),UCRT64)
	$(CC) $(LDFLAGS) -shared -Wl,--out-implib,$(IMPORT_LIB) -o $@ $(OBJECTS) -L$(AXE_BUILD_DIR) -lrustyaxe -lm
else ifeq ($(DARWIN_HOST),Darwin)
	$(CC) $(LDFLAGS) -dynamiclib -Wl,-install_name,@rpath/$(SONAME) -o $@ $(OBJECTS) -L$(AXE_BUILD_DIR) -lrustyaxe -lm
	ln -sfn $(notdir $@) $(BUILD_DIR)/librustyscript.dylib
else
	$(CC) $(LDFLAGS) -shared -Wl,-soname,$(SONAME) -o $@ $(OBJECTS) -L$(AXE_BUILD_DIR) -lrustyaxe -lm
	ln -sfn $(notdir $@) $(BUILD_DIR)/$(SONAME)
	ln -sfn $(SONAME) $(BUILD_DIR)/librustyscript.so
endif
$(PC_FILE): GNUmakefile | $(BUILD_DIR)
	@printf '%s\n' 'prefix=$(PREFIX)' 'libdir=$(LIBDIR)' 'includedir=$(INCLUDEDIR)' '' \
	 'Name: librustyscript' 'Description: RustyScript scripting runtime' \
	 'Version: $(VERSION)' 'Requires: librustyaxe' \
	 'Libs: -L$${libdir} -lrustyscript' 'Cflags: -I$${includedir}' > $@
	@grep -Fqx 'Libs: -L$${libdir} -lrustyscript' $(PC_FILE)
	@grep -Fqx 'Cflags: -I$${includedir}' $(PC_FILE)
$(BUILD_DIR)/test_syntax: rrscript.c tests/test_syntax.c rrscript.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) rrscript.c tests/test_syntax.c -o $@
$(BUILD_DIR)/test_runtime: runtime.c rrscript.c tests/test_runtime.c runtime.h rrscript.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) runtime.c rrscript.c tests/test_runtime.c -o $@
$(BUILD_DIR)/test_audio_logic: audio.logic.c tests/test_audio_logic.c audio.logic.h signal.gate.h GNUmakefile | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) audio.logic.c tests/test_audio_logic.c -lm -o $@
$(BUILD_DIR)/test_control_graph: control.graph.c audio.logic.c tests/test_control_graph.c control.graph.h audio.logic.h signal.gate.h GNUmakefile | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) control.graph.c audio.logic.c tests/test_control_graph.c -lm -o $@
$(BUILD_DIR)/test_patchbay: patchbay.c tests/test_patchbay.c patchbay.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) patchbay.c tests/test_patchbay.c -o $@
$(BUILD_DIR)/test_script_block: script.block.c script.block.patch.c patchbay.c runtime.c rrscript.c tests/test_script_block.c script.block.h runtime.h rrscript.h patchbay.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) script.block.c script.block.patch.c patchbay.c runtime.c rrscript.c tests/test_script_block.c -lm -o $@
$(BUILD_DIR)/test_signal_gate: tests/test_signal_gate.c signal.gate.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_signal_gate.c -lm -o $@
$(BUILD_DIR)/test_remote_pin: remote.pin.c tests/test_remote_pin.c remote.pin.h patchbay.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) remote.pin.c tests/test_remote_pin.c -o $@
test: $(BUILD_DIR)/test_remote_pin $(BUILD_DIR)/test_syntax $(BUILD_DIR)/test_runtime $(BUILD_DIR)/test_audio_logic $(BUILD_DIR)/test_control_graph $(BUILD_DIR)/test_patchbay $(BUILD_DIR)/test_script_block $(BUILD_DIR)/test_signal_gate
	$(BUILD_DIR)/test_remote_pin
	$(BUILD_DIR)/test_syntax
	$(BUILD_DIR)/test_runtime
	$(BUILD_DIR)/test_audio_logic
	$(BUILD_DIR)/test_control_graph
	$(BUILD_DIR)/test_patchbay
	$(BUILD_DIR)/test_script_block
	$(BUILD_DIR)/test_signal_gate
install: all
ifeq ($(MSYSTEM),UCRT64)
	install -Dm755 $(REAL_LIB) "$(DESTDIR)$(PREFIX)/bin/$(SONAME)"
	install -Dm644 $(IMPORT_LIB) "$(DESTDIR)$(LIBDIR)/$(notdir $(IMPORT_LIB))"
else ifeq ($(DARWIN_HOST),Darwin)
	install -Dm755 $(REAL_LIB) "$(DESTDIR)$(LIBDIR)/$(notdir $(REAL_LIB))"
	ln -sfn $(notdir $(REAL_LIB)) "$(DESTDIR)$(LIBDIR)/librustyscript.dylib"
else
	install -Dm755 $(REAL_LIB) "$(DESTDIR)$(LIBDIR)/$(notdir $(REAL_LIB))"
	ln -sfn $(notdir $(REAL_LIB)) "$(DESTDIR)$(LIBDIR)/$(SONAME)"
	ln -sfn $(SONAME) "$(DESTDIR)$(LIBDIR)/librustyscript.so"
endif
	install -d "$(DESTDIR)$(INCLUDEDIR)/librustyscript"
	install -m644 rrscript.h runtime.h audio.logic.h control.graph.h patchbay.h script.block.h signal.gate.h remote.pin.h "$(DESTDIR)$(INCLUDEDIR)/librustyscript/"
	install -Dm644 $(PC_FILE) "$(DESTDIR)$(LIBDIR)/pkgconfig/librustyscript.pc"
uninstall:
ifeq ($(MSYSTEM),UCRT64)
	rm -f "$(DESTDIR)$(PREFIX)/bin/$(SONAME)" "$(DESTDIR)$(LIBDIR)/$(notdir $(IMPORT_LIB))" "$(DESTDIR)$(LIBDIR)/pkgconfig/librustyscript.pc"
else ifeq ($(DARWIN_HOST),Darwin)
	rm -f "$(DESTDIR)$(LIBDIR)/$(notdir $(REAL_LIB))" "$(DESTDIR)$(LIBDIR)/librustyscript.dylib" "$(DESTDIR)$(LIBDIR)/pkgconfig/librustyscript.pc"
else
	rm -f "$(DESTDIR)$(LIBDIR)/$(notdir $(REAL_LIB))" "$(DESTDIR)$(LIBDIR)/$(SONAME)" "$(DESTDIR)$(LIBDIR)/librustyscript.so" "$(DESTDIR)$(LIBDIR)/pkgconfig/librustyscript.pc"
endif
	rm -f "$(DESTDIR)$(INCLUDEDIR)/librustyscript/rrscript.h" "$(DESTDIR)$(INCLUDEDIR)/librustyscript/runtime.h" "$(DESTDIR)$(INCLUDEDIR)/librustyscript/audio.logic.h" "$(DESTDIR)$(INCLUDEDIR)/librustyscript/control.graph.h" "$(DESTDIR)$(INCLUDEDIR)/librustyscript/patchbay.h" "$(DESTDIR)$(INCLUDEDIR)/librustyscript/signal.gate.h"
	rm -f "$(DESTDIR)$(INCLUDEDIR)/librustyscript/remote.pin.h"
	-rmdir "$(DESTDIR)$(INCLUDEDIR)/librustyscript"
clean:
	rm -rf "$(BUILD_DIR)"
