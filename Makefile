CC      ?= cc
CFLAGS  ?= -Os -Wall -Wextra -std=c11 -D_GNU_SOURCE -fno-asynchronous-unwind-tables
# relr: the xpm row pointers are ~1200 relocations, 29 KiB as rela
LDFLAGS ?= -Wl,-z,pack-relative-relocs -Wl,-z,noseparate-code
WM      = kwm
SRC     = src/main.c src/wl.c src/pet.c src/sprite.c src/$(WM).c
CHK     = /tmp/wpet.check.$$$$
Q       = $(if $(V),,@)

wpet: $(SRC) src/wpet.h
	$(Q)$(CC) $(CFLAGS) $(LDFLAGS) $(SRC) -o $@

# its own -Werror build, so no stale binary passes; memory itself needs a compositor, so bound what
# bounds it: file size, data+bss, libc as the only library
check:
	$(Q)$(CC) $(CFLAGS) -Werror $(LDFLAGS) $(SRC) -o $(CHK) && strip $(CHK) \
	 && s=$$(stat -c %s $(CHK)) && w=$$(size $(CHK) | awk 'NR == 2 { print $$2 + $$3 }') \
	 && n=$$(readelf -d $(CHK) | grep -c NEEDED); rm -f $(CHK); \
	 [ "$${s:-99999}" -le 98304 ] && [ "$$w" -le 49152 ] && [ "$$n" = 1 ] \
	 && echo "check ok ($$s B stripped, $$w B data+bss)" \
	 || { echo "check FAIL: build, or $$s B stripped > 96 KiB, $$w B data+bss > 48 KiB, $$n libraries > 1"; exit 1; }

install: wpet
	install -Dm755 wpet $(HOME)/.local/bin/wpet

clean:
	rm -f wpet

.PHONY: check install clean
