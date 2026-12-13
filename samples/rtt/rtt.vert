#version 450

layout(location = 0) in vec4 inPos;
layout(location = 1) in vec4 inColor;
layout(location = 2) in vec4 inUV;

// Written every frame into each cube's uniform buffer: projection * view *
// model. The draw reads the buffer when the command buffer is submitted.
// Set 1, binding 0: each pass binds its own cube's set.
layout(set = 1, binding = 0) uniform Block {
    mat4 mvp;
} block;

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUV;

// One vertex shader for both passes: the inner cube's fragment shader reads
// vColor, the outer cube's reads vUV.
void main()
{
    gl_Position = block.mvp * inPos;
    vColor = inColor;
    vUV = inUV.xy;
}
