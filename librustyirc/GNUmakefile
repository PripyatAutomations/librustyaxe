# MIT IRC library built alongside (but separately from) MIT RustyAxe.
.DEFAULT_GOAL := all
# Locate the owning librustyaxe checkout, regardless of the invocation cwd.
REPO_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
CC ?= cc
PKG_CONFIG ?= pkg-config
PREFIX ?= /usr
LIBDIR ?= $(if $(filter Darwin,$(shell uname -s)),$(PREFIX)/lib,$(PREFIX)/lib/$(shell $(CC) -dumpmachine))
INCLUDEDIR ?= $(PREFIX)/include
DESTDIR ?=
BUILD_DIR ?= $(REPO_ROOT)/build/irc
AXE_BUILD_DIR ?= $(REPO_ROOT)/build
VERSION ?= $(strip $(shell cat $(REPO_ROOT)/.version))
SOVERSION ?= 1
DARWIN_HOST := $(filter Darwin,$(shell uname -s))
SOURCES := irc.c connection.c irc.channel.c irc.modes.c irc.user.c irc.capab.c irc.commands.c irc.numerics.c irc.event.c irc.dispatch.c irc.audio.c irc.dcc.c
OBJECTS := $(addprefix $(BUILD_DIR)/,$(SOURCES:.c=.o))
HEADERS := $(filter-out internal.h,$(notdir $(wildcard *.h)))
ifeq ($(MSYSTEM),UCRT64)
REAL_LIB := $(BUILD_DIR)/librustyirc.dll
SONAME := librustyirc.dll
IMPORT_LIB := $(BUILD_DIR)/librustyirc.dll.a
else ifeq ($(DARWIN_HOST),Darwin)
REAL_LIB := $(BUILD_DIR)/librustyirc.$(SOVERSION).dylib
SONAME := librustyirc.$(SOVERSION).dylib
else
REAL_LIB := $(BUILD_DIR)/librustyirc.so.$(SOVERSION).$(VERSION)
SONAME := librustyirc.so.$(SOVERSION)
endif
PC_FILE := $(BUILD_DIR)/librustyirc.pc
IRC_CFLAGS := -I$(AXE_BUILD_DIR)/include $(shell $(PKG_CONFIG) --cflags glib-2.0 2>/dev/null) -std=gnu2x
IRC_LIBS := -L$(AXE_BUILD_DIR) -lrustyaxe $(if $(DARWIN_HOST),,-lbsd) $(shell $(PKG_CONFIG) --libs glib-2.0)
ifeq ($(MSYSTEM),UCRT64)
AXE_LIB := $(AXE_BUILD_DIR)/librustyaxe.dll
IRC_LIBS += -lmd -lws2_32
else ifeq ($(DARWIN_HOST),Darwin)
AXE_LIB := $(AXE_BUILD_DIR)/librustyaxe.$(SOVERSION).dylib
else
AXE_LIB := $(AXE_BUILD_DIR)/librustyaxe.so.$(SOVERSION).$(VERSION)
endif
.PHONY: all test tests install uninstall clean distclean
all: $(REAL_LIB) $(PC_FILE)

$(AXE_LIB):
	$(MAKE) -C "$(REPO_ROOT)" BUILD_DIR="$(abspath $(AXE_BUILD_DIR))" VERSION="$(VERSION)" SOVERSION="$(SOVERSION)" "$(abspath $@)"

# The parent creates generated headers and the include symlink used here.
$(BUILD_DIR)/%.o: %.c $(wildcard *.h) | $(AXE_LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(IRC_CFLAGS) $(CFLAGS) -fPIC -c -o $@ $<

$(REAL_LIB): $(OBJECTS) $(AXE_LIB)
ifeq ($(MSYSTEM),UCRT64)
	$(CC) $(LDFLAGS) -shared -Wl,--out-implib,$(IMPORT_LIB) -o $@ $(OBJECTS) $(IRC_LIBS)
else ifeq ($(DARWIN_HOST),Darwin)
	$(CC) $(LDFLAGS) -dynamiclib -Wl,-install_name,@rpath/$(SONAME) -o $@ $(OBJECTS) $(IRC_LIBS)
	ln -sfn $(notdir $@) $(BUILD_DIR)/librustyirc.dylib
else
	$(CC) $(LDFLAGS) -shared -Wl,-soname,$(SONAME) -o $@ $(OBJECTS) $(IRC_LIBS)
	ln -sfn $(notdir $@) $(BUILD_DIR)/$(SONAME)
	ln -sfn $(SONAME) $(BUILD_DIR)/librustyirc.so
endif

$(PC_FILE): GNUmakefile
	@mkdir -p $(BUILD_DIR)
	@printf '%s\n' 'prefix=$(PREFIX)' 'libdir=$(LIBDIR)' 'includedir=$(INCLUDEDIR)' '' \
	 'Name: librustyirc' 'Description: MIT IRC protocol library built with RustyAxe' \
	 'Version: $(VERSION)' 'Requires: librustyaxe' \
	 'Libs: -L$${libdir} -lrustyirc' 'Cflags: -I$${includedir}' > $@

$(BUILD_DIR)/test-autojoin: tests/autojoin.c $(REAL_LIB)
	$(CC) $(CPPFLAGS) $(IRC_CFLAGS) $(CFLAGS) -o $@ $< \
	  -L$(BUILD_DIR) -lrustyirc $(IRC_LIBS) \
	  -Wl,-rpath,$(BUILD_DIR) -Wl,-rpath,$(AXE_BUILD_DIR)

test tests: all $(BUILD_DIR)/test-autojoin
	@LD_LIBRARY_PATH="$(BUILD_DIR):$(AXE_BUILD_DIR):$${LD_LIBRARY_PATH:-}" $(BUILD_DIR)/test-autojoin
ifeq ($(DARWIN_HOST),Darwin)
	@otool -D $(REAL_LIB) | grep -q "$(SONAME)"
	@test -L $(BUILD_DIR)/librustyirc.dylib
else
	@readelf -d $(REAL_LIB) | grep -q 'SONAME.*$(SONAME)'
	@test -L $(BUILD_DIR)/$(SONAME)
endif
	@grep -Fqx 'Libs: -L$${libdir} -lrustyirc' $(PC_FILE)
	@grep -Fqx 'Cflags: -I$${includedir}' $(PC_FILE)

install: all
ifeq ($(MSYSTEM),UCRT64)
	install -Dm755 $(REAL_LIB) "$(DESTDIR)$(PREFIX)/bin/$(SONAME)"
	install -Dm644 $(IMPORT_LIB) "$(DESTDIR)$(LIBDIR)/$(notdir $(IMPORT_LIB))"
else ifeq ($(DARWIN_HOST),Darwin)
	install -Dm755 $(REAL_LIB) "$(DESTDIR)$(LIBDIR)/$(notdir $(REAL_LIB))"
	ln -sfn $(notdir $(REAL_LIB)) "$(DESTDIR)$(LIBDIR)/librustyirc.dylib"
else
	install -Dm755 $(REAL_LIB) "$(DESTDIR)$(LIBDIR)/$(notdir $(REAL_LIB))"
	ln -sfn $(notdir $(REAL_LIB)) "$(DESTDIR)$(LIBDIR)/$(SONAME)"
	ln -sfn $(SONAME) "$(DESTDIR)$(LIBDIR)/librustyirc.so"
endif
	install -d "$(DESTDIR)$(INCLUDEDIR)/librustyirc"
	@for h in $(HEADERS); do install -m644 "$$h" "$(DESTDIR)$(INCLUDEDIR)/librustyirc/$$h"; done
	install -Dm644 $(PC_FILE) "$(DESTDIR)$(LIBDIR)/pkgconfig/librustyirc.pc"

uninstall:
ifeq ($(MSYSTEM),UCRT64)
	rm -f "$(DESTDIR)$(PREFIX)/bin/$(SONAME)" "$(DESTDIR)$(LIBDIR)/$(notdir $(IMPORT_LIB))" "$(DESTDIR)$(LIBDIR)/pkgconfig/librustyirc.pc"
else
	rm -f "$(DESTDIR)$(LIBDIR)/$(notdir $(REAL_LIB))" "$(DESTDIR)$(LIBDIR)/$(SONAME)" "$(DESTDIR)$(LIBDIR)/librustyirc.so" "$(DESTDIR)$(LIBDIR)/pkgconfig/librustyirc.pc"
endif
	@for h in $(HEADERS); do rm -f "$(DESTDIR)$(INCLUDEDIR)/librustyirc/$$h"; done
	-rmdir "$(DESTDIR)$(INCLUDEDIR)/librustyirc"

clean distclean:
	rm -rf $(BUILD_DIR)
