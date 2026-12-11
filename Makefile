# PITH WM -- plain Makefile
#
#   make                 build ./pithwm
#   make test            build and run the unit tests
#   make install         install the program and the manual page
#   make clean           remove object files and binaries
#
# Variables:
#   PREFIX    installation prefix (default /usr/local)
#   CFLAGS    compiler optimisation flags (default -O2)
#   X11_CFLAGS / X11_LIBS   toolchain for Xlib
#   PNG       auto (default), 1 or 0 -- optional libpng decoration themes
#
# NetBSD installs X11 outside /usr, so build there with
#   make X11_CFLAGS=-I/usr/X11R7/include X11_LIBS="-L/usr/X11R7/lib -lX11"

CC       ?= cc
PREFIX   ?= /usr/local
BINDIR   ?= $(PREFIX)/bin
MANDIR   ?= $(PREFIX)/share/man/man1

CFLAGS   ?= -O2
WARN      = -std=c99 -Wall -Wextra -Wpedantic

X11_CFLAGS ?=
X11_LIBS   ?= -lX11

PNG ?= auto

OBJDIR = obj
SRC = src/main.c src/wm.c src/client.c src/plane.c src/state.c src/input.c \
      src/actions.c src/config.c src/decor.c src/icccm.c src/util.c
OBJ = $(SRC:src/%.c=$(OBJDIR)/%.o)
HDR = include/pithwm.h include/client.h include/config.h include/actions.h

CPPFLAGS += -Iinclude -D_POSIX_C_SOURCE=200809L $(X11_CFLAGS)
LIBS      = $(X11_LIBS)

ifeq ($(PNG),auto)
PNG_ENABLED := $(shell pkg-config --exists libpng 2>/dev/null && echo 1)
else
PNG_ENABLED := $(PNG)
endif
ifeq ($(PNG_ENABLED),1)
CPPFLAGS += -DHAVE_PNG $(shell pkg-config --cflags libpng 2>/dev/null)
LIBS     += $(shell pkg-config --libs libpng 2>/dev/null || echo -lpng)
endif

all: pithwm

$(OBJDIR):
	mkdir -p $(OBJDIR)

$(OBJDIR)/%.o: src/%.c $(HDR) | $(OBJDIR)
	$(CC) $(WARN) $(CFLAGS) $(CPPFLAGS) -c -o $@ $<

pithwm: $(OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJ) $(LIBS)

OBJECTS_UT = $(OBJDIR)/config.o $(OBJDIR)/plane.o $(OBJDIR)/state.o \
             $(OBJDIR)/util.o

$(OBJDIR)/test_config: tests/test_config.c $(OBJECTS_UT) $(HDR) | $(OBJDIR)
	$(CC) $(WARN) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_config.c $(OBJECTS_UT)

$(OBJDIR)/test_geometry: tests/test_geometry.c $(OBJECTS_UT) $(HDR) | $(OBJDIR)
	$(CC) $(WARN) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_geometry.c $(OBJECTS_UT)

test: $(OBJDIR)/test_config $(OBJDIR)/test_geometry
	./$(OBJDIR)/test_config
	./$(OBJDIR)/test_geometry

# Development helper for the manual test procedure (needs XTEST).
$(OBJDIR)/xprobe: tests/xprobe.c | $(OBJDIR)
	$(CC) $(WARN) $(CFLAGS) $(CPPFLAGS) -o $@ tests/xprobe.c $(X11_LIBS) -lXtst

xprobe: $(OBJDIR)/xprobe

install: pithwm
	install -d $(DESTDIR)$(BINDIR)
	install -m 755 pithwm $(DESTDIR)$(BINDIR)/pithwm
	install -d $(DESTDIR)$(MANDIR)
	install -m 644 man/pithwm.1 $(DESTDIR)$(MANDIR)/pithwm.1

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/pithwm
	rm -f $(DESTDIR)$(MANDIR)/pithwm.1

clean:
	rm -rf $(OBJDIR) pithwm

.PHONY: all test install uninstall clean xprobe
