# ps2vk-meshc: runs on the PC (WSL), built with the host compiler.

CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c99 -Wall -Wextra -I../../include

meshc: meshc.c cgltf.h ../../include/ps2vk.h ../../include/ps2vk_vu1_layout.h
	$(CC) $(CFLAGS) -o $@ meshc.c -lpng -lz -lm

clean:
	rm -f meshc

.PHONY: clean
