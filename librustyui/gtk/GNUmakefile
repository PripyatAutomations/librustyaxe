# SPDX-License-Identifier: MIT
# Optional GTK3 renderer: does not add GTK to librustyui.so or its TUI build.
.DEFAULT_GOAL := all
REPO_ROOT := $(abspath ../..)
CC ?= cc
PKG_CONFIG ?= pkg-config
PREFIX ?= /usr
LIBDIR ?= $(if $(filter Darwin,$(shell uname -s)),$(PREFIX)/lib,$(PREFIX)/lib/$(shell $(CC) -dumpmachine))
INCLUDEDIR ?= $(PREFIX)/include
DESTDIR ?=
VERSION ?= $(strip $(shell cat $(REPO_ROOT)/.version))
SOVERSION ?= 1
DARWIN_HOST := $(filter Darwin,$(shell uname -s))
BUILD_DIR ?= $(REPO_ROOT)/build/ui-gtk
UI_BUILD_DIR ?= $(REPO_ROOT)/build/ui
GTK_DEPS := gtk+-3.0 pangocairo
ifeq ($(MSYSTEM),UCRT64)
SONAME := librustyui-gtk.dll
REAL_LIB := $(BUILD_DIR)/librustyui-gtk.dll
IMPORT_LIB := $(BUILD_DIR)/librustyui-gtk.dll.a
UI_LIB := $(UI_BUILD_DIR)/librustyui.dll
else ifeq ($(DARWIN_HOST),Darwin)
SONAME := librustyui-gtk.$(SOVERSION).dylib
REAL_LIB := $(BUILD_DIR)/$(SONAME)
UI_LIB := $(UI_BUILD_DIR)/librustyui.$(SOVERSION).dylib
else
SONAME := librustyui-gtk.so.$(SOVERSION)
REAL_LIB := $(BUILD_DIR)/$(SONAME).$(VERSION)
UI_LIB := $(UI_BUILD_DIR)/librustyui.so
endif
PC_FILE := $(BUILD_DIR)/librustyui-gtk.pc
GTK_CFLAGS = -std=gnu2x -I$(REPO_ROOT) $(shell $(PKG_CONFIG) --cflags $(GTK_DEPS))
GTK_LIBS = -L$(UI_BUILD_DIR) -lrustyui $(shell $(PKG_CONFIG) --libs $(GTK_DEPS)) -lm

.PHONY: all clean install uninstall check
all: $(REAL_LIB) $(PC_FILE)

$(UI_LIB):
	$(MAKE) -C .. WITH_CURSES=false all

$(BUILD_DIR)/renderer.o: renderer.c ../gtk.patchbay.render.h ../gtk.patchbay.render-impl.h ../patchbay.wire.h ../patchbay.style.h $(UI_LIB)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(GTK_CFLAGS) $(CFLAGS) -fPIC -c $< -o $@

$(BUILD_DIR)/schematic.o: schematic.c ../gtk.schematic.h ../schematic.h ../patchbay.wire.h $(UI_LIB)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(GTK_CFLAGS) $(CFLAGS) -fPIC -c $< -o $@

PATCH_OBJS := $(BUILD_DIR)/patchbay.controls.o $(BUILD_DIR)/patchbay.view.o $(BUILD_DIR)/patchbay.page.o $(BUILD_DIR)/patchbay.history.o $(BUILD_DIR)/patchbay.editor.o
$(PATCH_OBJS): $(BUILD_DIR)/%.o: %.c GNUmakefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(GTK_CFLAGS) $(CFLAGS) -fPIC -MMD -MP -c $< -o $@

-include $(PATCH_OBJS:.o=.d)

$(REAL_LIB): $(BUILD_DIR)/renderer.o $(BUILD_DIR)/schematic.o $(PATCH_OBJS) $(UI_LIB)
ifeq ($(MSYSTEM),UCRT64)
	$(CC) $(LDFLAGS) -shared -Wl,--out-implib,$(IMPORT_LIB) -o $@ $(BUILD_DIR)/renderer.o $(BUILD_DIR)/schematic.o $(PATCH_OBJS) $(GTK_LIBS)
else ifeq ($(DARWIN_HOST),Darwin)
	$(CC) $(LDFLAGS) -dynamiclib -Wl,-install_name,@rpath/$(SONAME) -o $@ $(BUILD_DIR)/renderer.o $(BUILD_DIR)/schematic.o $(PATCH_OBJS) $(GTK_LIBS)
	ln -sfn $(notdir $@) $(BUILD_DIR)/librustyui-gtk.dylib
else
	$(CC) $(LDFLAGS) -shared -Wl,-soname,$(SONAME) -o $@ $(BUILD_DIR)/renderer.o $(BUILD_DIR)/schematic.o $(PATCH_OBJS) $(GTK_LIBS)
	ln -sfn $(notdir $@) $(BUILD_DIR)/$(SONAME)
	ln -sfn $(SONAME) $(BUILD_DIR)/librustyui-gtk.so
endif

$(PC_FILE): GNUmakefile
	@mkdir -p $(BUILD_DIR)
	@printf '%s\n' 'prefix=$(PREFIX)' 'libdir=$(LIBDIR)' 'includedir=$(INCLUDEDIR)' '' \
	  'Name: librustyui-gtk' 'Description: Reusable GTK3 patchbay renderer, layout and hit testing' \
	  'Version: $(VERSION)' 'Requires: gtk+-3.0 pangocairo librustyui' \
	  'Libs: -L$${libdir} -lrustyui-gtk' \
	  'Cflags: -I$${includedir}' > $@

$(BUILD_DIR)/test_editor.o: test_editor.c ../gtk.patchbay.editor.h ../gtk.patchbay.controls.h ../patchbay.h ../patchbay.group.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(GTK_CFLAGS) $(CFLAGS) -fPIC -c $< -o $@

$(BUILD_DIR)/test_controls.o: test_controls.c ../gtk.patchbay.controls.h ../patchbay.arrange.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(GTK_CFLAGS) $(CFLAGS) -fPIC -c $< -o $@

$(BUILD_DIR)/test_schematic: test_schematic.c $(REAL_LIB)
	$(CC) $(CPPFLAGS) $(GTK_CFLAGS) $(CFLAGS) -o $@ $< -L$(BUILD_DIR) $(GTK_LIBS) -lrustyui-gtk

$(BUILD_DIR)/test_controls: $(BUILD_DIR)/test_controls.o $(REAL_LIB)
	$(CC) $(LDFLAGS) -o $@ $< -L$(BUILD_DIR) -lrustyui-gtk $(GTK_LIBS)

$(BUILD_DIR)/test_page_manage: test_page_manage.c $(REAL_LIB)
	$(CC) $(CPPFLAGS) $(GTK_CFLAGS) $(CFLAGS) -o $@ $< -L$(BUILD_DIR) -lrustyui-gtk $(GTK_LIBS)

.PHONY: test-page-manage
test-page-manage: $(BUILD_DIR)/test_page_manage
	@LD_LIBRARY_PATH="$(abspath $(BUILD_DIR)):$(abspath $(UI_BUILD_DIR)):$(abspath $(REPO_ROOT)/build):$(abspath $(REPO_ROOT)/build/script):$LD_LIBRARY_PATH" "$<"

check: $(BUILD_DIR)/renderer.o $(BUILD_DIR)/schematic.o $(BUILD_DIR)/test_editor.o $(BUILD_DIR)/test_controls $(BUILD_DIR)/test_schematic
	@LD_LIBRARY_PATH="$(abspath $(BUILD_DIR)):$(abspath $(UI_BUILD_DIR)):$(abspath $(REPO_ROOT)/build):$(abspath $(REPO_ROOT)/build/script):$LD_LIBRARY_PATH" $(BUILD_DIR)/test_controls
	@LD_LIBRARY_PATH="$(abspath $(BUILD_DIR)):$(abspath $(UI_BUILD_DIR)):$(abspath $(REPO_ROOT)/build):$(abspath $(REPO_ROOT)/build/script):$$LD_LIBRARY_PATH" $(BUILD_DIR)/test_schematic
	@echo "RustyUI GTK renderer, schematic and embeddable editor verified independently of RustyRig"

install: all
ifeq ($(MSYSTEM),UCRT64)
	install -Dm755 $(REAL_LIB) "$(DESTDIR)$(PREFIX)/bin/$(SONAME)"
	install -Dm644 $(IMPORT_LIB) "$(DESTDIR)$(LIBDIR)/$(notdir $(IMPORT_LIB))"
else ifeq ($(DARWIN_HOST),Darwin)
	install -Dm755 $(REAL_LIB) "$(DESTDIR)$(LIBDIR)/$(notdir $(REAL_LIB))"
	ln -sfn $(notdir $(REAL_LIB)) "$(DESTDIR)$(LIBDIR)/librustyui-gtk.dylib"
else
	install -Dm755 $(REAL_LIB) "$(DESTDIR)$(LIBDIR)/$(notdir $(REAL_LIB))"
	ln -sfn $(notdir $(REAL_LIB)) "$(DESTDIR)$(LIBDIR)/$(SONAME)"
	ln -sfn $(SONAME) "$(DESTDIR)$(LIBDIR)/librustyui-gtk.so"
endif
	install -Dm644 $(PC_FILE) "$(DESTDIR)$(LIBDIR)/pkgconfig/librustyui-gtk.pc"

uninstall:
ifeq ($(MSYSTEM),UCRT64)
	rm -f "$(DESTDIR)$(PREFIX)/bin/$(SONAME)" "$(DESTDIR)$(LIBDIR)/$(notdir $(IMPORT_LIB))" "$(DESTDIR)$(LIBDIR)/pkgconfig/librustyui-gtk.pc"
else
	rm -f "$(DESTDIR)$(LIBDIR)/$(notdir $(REAL_LIB))" "$(DESTDIR)$(LIBDIR)/$(SONAME)" "$(DESTDIR)$(LIBDIR)/librustyui-gtk.so" "$(DESTDIR)$(LIBDIR)/pkgconfig/librustyui-gtk.pc"
endif

clean:
	rm -rf $(BUILD_DIR)
