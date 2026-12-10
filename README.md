# ps2vk

ps2vk is a graphics API for the PlayStation 2 modeled on Vulkan. Applications follow the same structure as a Vulkan program: resources are created up front, drawing work is recorded into command buffers, and the recorded work is submitted to the hardware. ps2vk translates that work into operations on the PS2's graphics hardware.

ps2vk includes a shader compiler, which allows shaders to be written in GLSL rather than PS2 assembly. For more technical details, view the [documentation](https://parkerallan.github.io/ps2vk/).

## Shaders

You write shaders in GLSL, and the build turns each shader into a file your program loads. ps2vk supports these shader types:

| Shader type | What the shader is for |
| --- | --- |
| Vertex | Positioning and coloring each corner of your models |
| Fragment | Texturing, transparency and fog |
| Compute | General calculations, such as simulating water |
| Task and mesh | Building geometry on the fly, such as blades of grass |
| Tessellation | Splitting shapes into more triangles for smoother surfaces |

## Concept mapping

Those coming from Vulkan will find the same design pattern, where we write a command list of drawing instructions into memory, then tell the graphics hardware to draw it. Here's some examples of the object model:

| Vulkan | ps2vk | PS2 hardware |
| --- | --- | --- |
| `VkInstance`, `VkDevice`, `VkQueue` | `PvkInstance`, `PvkDevice`, `PvkQueue` | DMA channel setup; one device, with graphics, compute and transfer queues |
| `VkBuffer` | `PvkBuffer` | EE main RAM, sent to VU1 with `UNPACK` |
| `VkImage` | `PvkImage` | GS VRAM with a GS pixel format |
| `VkShaderModule` | `PvkShaderModule` | A `.pvs` file from `shaderc`: VU1 microcode, or GS settings for a fragment shader |
| `VkPipelineLayout` | `PvkPipelineLayout` | Which bytes of VU1's push constant range each shader stage reads, and which descriptor sets it expects |
| `VkSampler` | `PvkSampler` | GS `TEX1` filters and `CLAMP` wrap modes |
| `VkDescriptorSet` | `PvkDescriptorSet` | The texture and sampler a draw reads, written into GS `TEX0`/`TEX1`/`CLAMP` with the draw state, and the uniform buffers its vertex shader reads, sent to VU1 memory with `UNPACK` |
| `VkPipeline` | `PvkPipeline` | Compiled shaders + GS state |
| `VkCommandBuffer` | `PvkCommandBuffer` | A VIF1 DMA chain in main RAM |
| `vkCmdBeginRendering` | `pvkCmdBeginRendering` | GS `FRAME`, `ZBUF`, `SCISSOR`, `XYOFFSET`; a clear is a rectangle draw |
| `VkFence` | `PvkFence` | A GS `SIGNAL` whose interrupt wakes the waiting CPU thread |
| `VkSwapchainKHR` | `PvkSwapchain` | Framebuffers in VRAM, switched with `DISPFB` at vsync; NTSC, PAL or 480p like a `VK_KHR_display` mode |

## Status

[PLAN.md](PLAN.md) lists every planned feature, with the ones already implemented marked ✓. The [API reference](https://parkerallan.github.io/ps2vk/) is rebuilt from `include/ps2vk.h` on every push.

## Setup

ps2vk builds on Linux. On Windows, use WSL.

1. **Windows only:** install WSL with Ubuntu from an administrator PowerShell, then open the Ubuntu terminal for every step after this one:

   ```powershell
   wsl --install -d Ubuntu
   ```

2. Install the build tools and the GLSL compiler:

   ```bash
   sudo apt update
   sudo apt install build-essential git curl glslang-tools spirv-tools
   ```

3. Download the prebuilt ps2dev toolchain and unpack the archive into your home folder (the archive creates `~/ps2dev`):

   ```bash
   curl -L -o ps2dev.tar.gz https://github.com/ps2dev/ps2dev/releases/download/latest/ps2dev-ubuntu-latest.tar.gz
   tar xzf ps2dev.tar.gz -C ~
   ```

4. Add these lines to the end of `~/.bashrc`:

   ```bash
   export PS2DEV=$HOME/ps2dev
   export PS2SDK=$PS2DEV/ps2sdk
   export GSKIT=$PS2DEV/gsKit
   export PATH=$PATH:$PS2DEV/bin:$PS2DEV/ee/bin:$PS2DEV/iop/bin:$PS2DEV/dvp/bin:$PS2SDK/bin
   ```

   Then load them into the current terminal:

   ```bash
   source ~/.bashrc
   ```

5. Clone ps2vk and build:

   ```bash
   git clone https://github.com/parkerallan/ps2vk.git
   cd ps2vk
   make
   ```

   `make` builds the library (`lib/libps2vk.a`), the shader compiler (`tools/shaderc/shaderc`) and every sample under `samples/`, each with its `.pvs` shader files. `make test` runs the shader compiler's tests.

6. Run a sample in [PCSX2](https://pcsx2.net):
   - PCSX2 needs a BIOS dumped from your own PS2.
   - In PCSX2's settings, turn on **Enable Host Filesystem**. The samples load their shaders and textures through `host:`, which PCSX2 maps to the ELF's folder.
   - Open the ELF with **System > Start File**, for example `samples/cube/cube.elf`.
