# Run as `make -f <source>/Makefile` in a folder that `configure` wrote config.mk into.
include config.mk

all: libbecommands.a

becommands.o: $(SRCDIR)/becommands.c $(SRCDIR)/becommands.h
	$(CC) $(CFLAGS) -I$(SRCDIR) -c $(SRCDIR)/becommands.c -o $@

libbecommands.a: becommands.o
	ar rcs $@ becommands.o

install: libbecommands.a
	mkdir -p $(DESTDIR)$(PREFIX)/lib/pkgconfig $(DESTDIR)$(PREFIX)/include
	cp libbecommands.a $(DESTDIR)$(PREFIX)/lib/
	cp $(SRCDIR)/becommands.h $(DESTDIR)$(PREFIX)/include/
	sed 's|@PREFIX@|$(PREFIX)|' $(SRCDIR)/becommands.pc.in > $(DESTDIR)$(PREFIX)/lib/pkgconfig/becommands.pc

.PHONY: all install
