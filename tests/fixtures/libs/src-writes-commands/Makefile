# Run in a folder that `configure` wrote config.mk into. Builds into lib/ of that folder, so a
# recipe that copies the source tree and builds in the copy writes into the copied lib/.
include config.mk

all: lib/libsrcwritescmd.a

lib/srcwritescmd.o: $(SRCDIR)/lib/srcwritescmd.c $(SRCDIR)/include/srcwritescmd.h
	mkdir -p lib
	$(CC) $(CFLAGS) -I$(SRCDIR)/include -c $(SRCDIR)/lib/srcwritescmd.c -o $@

lib/libsrcwritescmd.a: lib/srcwritescmd.o
	ar rcs $@ lib/srcwritescmd.o

install: lib/libsrcwritescmd.a
	mkdir -p $(DESTDIR)$(PREFIX)/lib/pkgconfig $(DESTDIR)$(PREFIX)/include
	cp lib/libsrcwritescmd.a $(DESTDIR)$(PREFIX)/lib/
	cp $(SRCDIR)/include/srcwritescmd.h $(DESTDIR)$(PREFIX)/include/
	sed 's|@PREFIX@|$(PREFIX)|' $(SRCDIR)/srcwritescmd.pc.in > $(DESTDIR)$(PREFIX)/lib/pkgconfig/srcwritescmd.pc

.PHONY: all install
