# ps2vk-fontc: runs on the PC (WSL), built with the host compiler.

CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c99 -Wall -Wextra

fontc: fontc.c stb_truetype.h
	$(CC) $(CFLAGS) -o $@ fontc.c -lm

clean:
	rm -f fontc

.PHONY: clean
