# ps2vk rain sample: a night rain scene drawn with every primitive topology.
# Shaders: GLSL -> SPIR-V (glslangValidator) -> ps2vk-shaderc -> .pvs files the sample loads from host:.

PS2VK   = ../..
SHADERC = $(PS2VK)/tools/shaderc/shaderc

EE_BIN  = rain.elf
EE_OBJS = main.o
SHADERS = build/rain_vert.pvs build/rain_frag.pvs
EE_INCS = -I$(PS2VK)/include
EE_LIBS = -L$(PS2VK)/lib -L$(PS2SDK)/ports/lib -lps2vk -ldraw -lgraph -lpacket2 -ldma -lpng -lz -lmath3d -lm
EE_WARNFLAGS = -Wall -Wextra

all: $(EE_BIN) $(SHADERS)

build/%.spv: %
	@mkdir -p build
	glslangValidator -V -g -o $@ $<

build/rain_vert.pvs: build/rain.vert.spv $(SHADERC)
	$(SHADERC) $< -o build/rain_vert

build/rain_frag.pvs: build/rain.frag.spv $(SHADERC)
	$(SHADERC) $< -o build/rain_frag

main.o: $(PS2VK)/include/ps2vk.h

clean:
	rm -rf build $(EE_BIN) main.o

.PHONY: all clean

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
