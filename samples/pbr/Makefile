# ps2vk pbr sample: a glTF model drawn with its whole metallic-roughness material, mirroring a texture rendered every frame.
# Model: glTF -> ps2vk-meshc -> build/helmet.pvm, which the sample loads from host:.
# Sky: assets/sky.png, read at run time from host:.
# Shaders: the material passes' programs are built into libps2vk.a.

PS2VK   = ../..
MESHC   = $(PS2VK)/tools/meshc/meshc
SHADERC = $(PS2VK)/tools/shaderc/shaderc

EE_BIN  = pbr.elf
EE_OBJS = main.o
SHADERS = build/sky_vert.pvs build/sky_frag.pvs build/skymap_vert.pvs
EE_INCS = -I$(PS2VK)/include -I$(PS2SDK)/ports/include
EE_LIBS = -L$(PS2VK)/lib -L$(PS2SDK)/ports/lib -lps2vk -ldraw -lgraph -lpacket2 -ldma -lpng -lz -lmath3d -lm
EE_WARNFLAGS = -Wall -Wextra

all: $(EE_BIN) build/helmet.pvm $(SHADERS)

build/helmet.pvm: assets/helmet.gltf assets/helmet.bin $(MESHC)
	@mkdir -p build
	$(MESHC) $< -o $@ --position R32G32B32_SFLOAT --normal R8G8B8_SNORM --texcoord R32G32_SFLOAT \
		--image-format T8 --color-table-format CT32

build/%.spv: %
	@mkdir -p build
	glslangValidator -V -g -o $@ $<

build/sky_vert.pvs: build/sky.vert.spv $(SHADERC)
	$(SHADERC) $< -o build/sky_vert

build/sky_frag.pvs: build/sky.frag.spv $(SHADERC)
	$(SHADERC) $< -o build/sky_frag

build/skymap_vert.pvs: build/skymap.vert.spv $(SHADERC)
	$(SHADERC) $< -o build/skymap_vert

main.o: $(PS2VK)/include/ps2vk.h

clean:
	rm -rf build $(EE_BIN) main.o

.PHONY: all clean
.SECONDARY:

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
