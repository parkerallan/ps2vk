# ps2vk runtime library (libps2vk.a), built with the ps2dev toolchain.
# Needs PS2SDK set and the ps2dev bin directories on PATH.

EE_LIB  = lib/libps2vk.a
EE_OBJS = src/pvk_device.o src/pvk_swapchain.o src/pvk_image.o src/pvk_sampler.o src/pvk_memory.o src/pvk_shader.o \
          src/pvk_descriptor.o src/pvk_pipeline.o src/pvk_tess.o src/pvk_cmd.o src/pvk_queue.o src/pvk_query.o \
          src/ps2vk_lib.o tools/rml/ps2vk_rml.o
RML_SHADERS = tools/rml/build/ps2vk_rml_solid_vert.c tools/rml/build/ps2vk_rml_solid_frag.c \
              tools/rml/build/ps2vk_rml_image_vert.c tools/rml/build/ps2vk_rml_image_frag.c
MATERIAL_SHADERS = src/material/build/pbr_environment_vert.c src/material/build/pbr_mirror_vert.c src/material/build/pbr_metal_vert.c \
                   src/material/build/pbr_diffuse_vert.c src/material/build/pbr_emissive_vert.c \
                   src/material/build/pbr_lit_vert.c src/material/build/pbr_base_color_frag.c \
                   src/material/build/pbr_emissive_frag.c src/material/build/pbr_environment_frag.c \
                   src/material/build/pbr_composite_frag.c src/material/build/pbr_composite_mask_frag.c src/material/build/pbr_emissive_mask_frag.c \
                   src/material/build/pbr_metal_frag.c src/material/build/pbr_metal_mask_frag.c \
                   src/material/build/skin_vert.c
EE_INCS = -Iinclude -I$(PS2SDK)/ports/include
EE_WARNFLAGS = -Wall -Wextra

all: $(EE_LIB) shaderc fontc clear triangle cube lighting rain rtt water grass gui meshc pbr skinning

$(EE_OBJS): include/ps2vk.h include/ps2vk_vu1_layout.h src/pvk_internal.h

tools/rml/ps2vk_rml.o: $(RML_SHADERS)

src/ps2vk_lib.o: $(MATERIAL_SHADERS)

src/material/build/pbr_base_color.frag.spv: src/material/pbr.frag
	@mkdir -p src/material/build
	glslangValidator -V -g -DBINDING=0 -o $@ $<

src/material/build/pbr_emissive.frag.spv: src/material/pbr.frag
	@mkdir -p src/material/build
	glslangValidator -V -g -DBINDING=4 -o $@ $<

src/material/build/pbr_environment.frag.spv: src/material/pbr.frag
	@mkdir -p src/material/build
	glslangValidator -V -g -DBINDING=7 -o $@ $<

src/material/build/pbr_composite.frag.spv: src/material/pbr.frag
	@mkdir -p src/material/build
	glslangValidator -V -g -DBINDING=1 -o $@ $<

src/material/build/pbr_composite_mask.frag.spv: src/material/pbr.frag
	@mkdir -p src/material/build
	glslangValidator -V -g -DBINDING=1 -DMASK=0.03125 -o $@ $<

src/material/build/pbr_emissive_mask.frag.spv: src/material/pbr.frag
	@mkdir -p src/material/build
	glslangValidator -V -g -DBINDING=4 -DMASK=0.25 -o $@ $<

src/material/build/pbr_metal.frag.spv: src/material/pbr.frag
	@mkdir -p src/material/build
	glslangValidator -V -g -DBINDING=3 -o $@ $<

src/material/build/pbr_metal_mask.frag.spv: src/material/pbr.frag
	@mkdir -p src/material/build
	glslangValidator -V -g -DBINDING=3 -DMASK=0.25 -o $@ $<

src/material/build/%.spv: src/material/%
	@mkdir -p src/material/build
	glslangValidator -V -g -o $@ $<

src/material/build/%_vert.c: src/material/build/%.vert.spv | shaderc
	tools/shaderc/shaderc $< -o src/material/build/$*_vert
	bin2c src/material/build/$*_vert.pvs $@ pvkl_material_$*_vert

src/material/build/%_frag.c: src/material/build/%.frag.spv | shaderc
	tools/shaderc/shaderc $< -o src/material/build/$*_frag
	bin2c src/material/build/$*_frag.pvs $@ pvkl_material_$*_frag

tools/rml/build/ps2vk_rml_%.spv: tools/rml/ps2vk_rml_%
	@mkdir -p tools/rml/build
	glslangValidator -V -g -o $@ $<

tools/rml/build/ps2vk_rml_%_vert.c: tools/rml/build/ps2vk_rml_%.vert.spv | shaderc
	tools/shaderc/shaderc $< -o tools/rml/build/ps2vk_rml_$*_vert
	bin2c tools/rml/build/ps2vk_rml_$*_vert.pvs $@ pvkg_$*_vert

tools/rml/build/ps2vk_rml_%_frag.c: tools/rml/build/ps2vk_rml_%.frag.spv | shaderc
	tools/shaderc/shaderc $< -o tools/rml/build/ps2vk_rml_$*_frag
	bin2c tools/rml/build/ps2vk_rml_$*_frag.pvs $@ pvkg_$*_frag

shaderc:
	$(MAKE) -C tools/shaderc

fontc:
	$(MAKE) -C tools/fontc

meshc:
	$(MAKE) -C tools/meshc

clear: $(EE_LIB)
	$(MAKE) -C samples/clear

triangle: $(EE_LIB) shaderc
	$(MAKE) -C samples/triangle

cube: $(EE_LIB) shaderc
	$(MAKE) -C samples/cube

lighting: $(EE_LIB) shaderc
	$(MAKE) -C samples/lighting

rain: $(EE_LIB) shaderc
	$(MAKE) -C samples/rain

rtt: $(EE_LIB) shaderc
	$(MAKE) -C samples/rtt

water: $(EE_LIB) shaderc
	$(MAKE) -C samples/water

grass: $(EE_LIB) shaderc
	$(MAKE) -C samples/grass

gui: $(EE_LIB) fontc
	$(MAKE) -C samples/gui

pbr: $(EE_LIB) shaderc meshc
	$(MAKE) -C samples/pbr

skinning: $(EE_LIB) fontc meshc
	$(MAKE) -C samples/skinning

test:
	$(MAKE) -C tools/shaderc test

docs:
	doxygen Doxyfile

clean:
	rm -f $(EE_LIB) $(EE_OBJS)
	rm -rf tools/rml/build src/material/build
	$(MAKE) -C tools/shaderc clean
	$(MAKE) -C tools/fontc clean
	$(MAKE) -C tools/meshc clean
	$(MAKE) -C samples/clear clean
	$(MAKE) -C samples/triangle clean
	$(MAKE) -C samples/cube clean
	$(MAKE) -C samples/lighting clean
	$(MAKE) -C samples/rain clean
	$(MAKE) -C samples/rtt clean
	$(MAKE) -C samples/water clean
	$(MAKE) -C samples/grass clean
	$(MAKE) -C samples/gui clean
	$(MAKE) -C samples/pbr clean
	$(MAKE) -C samples/skinning clean

.PHONY: all shaderc fontc meshc clear triangle cube lighting rain rtt water grass gui pbr skinning test docs clean

# The PS2 build rules come from ps2sdk. `make test` and `make docs` run on the
# PC alone, so they work without PS2SDK set.
ifneq ($(PS2SDK),)
include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
else
$(EE_LIB):
	$(error PS2SDK is not set; see the Setup section of README.md)
endif
