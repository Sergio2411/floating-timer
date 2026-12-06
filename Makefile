CC ?= cc
PKGS = gtk+-3.0 libcanberra
CFLAGS ?= -O2 -Wall -Wextra -std=c11
CFLAGS += $(shell pkg-config --cflags $(PKGS)) -DICON_FILE=\"$(CURDIR)/icon.png\"
LIBS = $(shell pkg-config --libs $(PKGS)) -lm
PREFIX ?= $(HOME)/.local
BINDIR = $(DESTDIR)$(PREFIX)/bin
APPDIR = $(DESTDIR)$(PREFIX)/share/applications
ICONDIR = $(DESTDIR)$(PREFIX)/share/icons/hicolor/256x256/apps

.PHONY: all clean run install uninstall

all: temporizador

temporizador: src/temporizador.c icon.png
	$(CC) $(CFLAGS) -o $@ src/temporizador.c $(LIBS)

icon.png: icon.svg
	rsvg-convert -w 256 -h 256 -o $@ $<

run: temporizador
	./temporizador

install: temporizador icon.png temporizador.desktop
	install -d $(BINDIR) $(APPDIR) $(ICONDIR)
	install -m 755 temporizador $(BINDIR)/temporizador
	install -m 644 temporizador.desktop $(APPDIR)/temporizador.desktop
	install -m 644 icon.png $(ICONDIR)/temporizador.png
	-update-desktop-database $(APPDIR) >/dev/null 2>&1 || true
	-gtk-update-icon-cache -f -t $(DESTDIR)$(PREFIX)/share/icons/hicolor >/dev/null 2>&1 || true

uninstall:
	rm -f $(BINDIR)/temporizador
	rm -f $(APPDIR)/temporizador.desktop
	rm -f $(ICONDIR)/temporizador.png
	-update-desktop-database $(APPDIR) >/dev/null 2>&1 || true

clean:
	rm -f temporizador icon.png
