# ps2vk skinning sample: the glTF Fox played with the animation player, its clips switched with the pad.
# Model: assets/Fox.glb -> ps2vk-meshc -> build/fox.pvm, which the sample loads from host:.
# Shaders: the skinning programs are built into libps2vk.a.

PS2VK = ../..
MESHC = $(PS2VK)/tools/meshc/meshc
FONTC = $(PS2VK)/tools/fontc/fontc

FONT_SIZES = 16

EE_BIN  = skinning.elf
EE_OBJS = main.o
EE_INCS = -I$(PS2VK)/include -I$(PS2SDK)/ports/include
EE_LIBS = -L$(PS2VK)/lib -L$(PS2SDK)/ports/lib -lps2vk -ldraw -lgraph -lpacket2 -ldma -lpad -lpng -lz -lmath3d -lm
EE_WARNFLAGS = -Wall -Wextra

all: $(EE_BIN) build/fox.pvm build/font.pvf

build/fox.pvm: assets/Fox.glb $(MESHC)
	@mkdir -p build
	$(MESHC) $< -o $@ --position R32G32B32_SFLOAT --texcoord R32G32_SFLOAT --joints R8G8B8A8_USCALED \
		--weights R32G32B32A32_SFLOAT --image-format T4 --color-table-format CT32

build/font.pvf: assets/PressStart2P-Regular.ttf $(FONTC)
	@mkdir -p build
	$(FONTC) $< -o $@ $(FONT_SIZES)

main.o: $(PS2VK)/include/ps2vk.h

clean:
	rm -rf build $(EE_BIN) main.o

.PHONY: all clean

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
