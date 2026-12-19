# ps2vk gui sample: an equipment menu built from the GUI library, driven by pad 1.
# The PNGs in assets/ are read at run time, relative to the folder the ELF was booted from (host:).
# Font: TTF -> ps2vk-fontc -> build/font.pvf, which the sample loads from host:.

PS2VK = ../..
FONTC = $(PS2VK)/tools/fontc/fontc

FONT_SIZES = 16

EE_BIN  = gui.elf
EE_OBJS = main.o
EE_INCS = -I$(PS2VK)/include -I$(PS2SDK)/ports/include
EE_LIBS = -L$(PS2VK)/lib -L$(PS2SDK)/ports/lib -lps2vk -ldraw -lgraph -lpacket2 -ldma -lpad -lpng -lz -lmath3d -lm
EE_WARNFLAGS = -Wall -Wextra

all: $(EE_BIN) build/font.pvf

build/font.pvf: assets/PressStart2P-Regular.ttf $(FONTC)
	@mkdir -p build
	$(FONTC) $< -o $@ $(FONT_SIZES)

main.o: $(PS2VK)/include/ps2vk.h

clean:
	rm -rf build $(EE_BIN) main.o

.PHONY: all clean

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
