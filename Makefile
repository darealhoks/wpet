CC      ?= cc
CFLAGS  ?= -Os -Wall -Wextra -std=c11 -D_GNU_SOURCE
LDLIBS  = -lm
SRC     = $(wildcard src/*.c)
Q       = $(if $(V),,@)

wpet: $(SRC) $(wildcard src/*.h)
	$(Q)$(CC) $(CFLAGS) $(SRC) -o $@ $(LDLIBS)

check:
	$(Q)$(MAKE) -s wpet CFLAGS="$(CFLAGS) -Werror -g" >/dev/null && strip -o /tmp/wpet.$$$$ wpet \
	 && s=$$(stat -c %s /tmp/wpet.$$$$) && rm /tmp/wpet.$$$$ \
	 && [ $$s -le 65536 ] && echo "check ok ($$s B stripped)" || { echo "check FAIL: binary $$s B > 64 KiB"; exit 1; }

install: wpet
	install -Dm755 wpet $(HOME)/.local/bin/wpet

clean:
	rm -f wpet

.PHONY: check install clean
