CC      ?= gcc
CFLAGS  ?= -O3 -Wall -Wextra -Wno-unused-parameter
LIBS    ?= -lbcm_host

SRC     := fb2ami.c ps_protocol.c

.PHONY: all zero pi4 native clean install

all: zero pi4 native

zero: fb2ami.zero
pi4: fb2ami.pi4
native: fb2ami.native

fb2ami.zero: $(SRC)
	$(CC) $(CFLAGS) -mcpu=cortex-a53 -o $@ $(SRC) $(LIBS)

fb2ami.pi4: $(SRC)
	$(CC) $(CFLAGS) -mcpu=cortex-a72 -o $@ $(SRC) $(LIBS)

fb2ami.native: $(SRC)
	$(CC) $(CFLAGS) -march=native -o $@ $(SRC) $(LIBS)

clean:
	rm -f fb2ami.zero fb2ami.pi4 fb2ami.native fb2ami

# optional: install chosen binary name into /usr/local/bin/fb2ami
# usage: sudo make install BIN=fb2ami.zero
install:
	install -m 0755 -D "$(BIN)" /usr/local/bin/fb2ami

