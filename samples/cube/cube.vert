#version 450

layout(location = 0) in vec4 inPos;
layout(location = 1) in vec4 inUV;

// Written every frame into the uniform buffer: projection * view * model of
// the spinning cube, column-major (four columns of 16 bytes). The draw reads
// the buffer when the command buffer is submitted. Set 0, binding 1.
layout(set = 0, binding = 1) uniform Block {
    mat4 mvp;
} block;

layout(location = 1) out vec2 vUV;

void main()
{
    gl_Position = block.mvp * inPos;
    vUV = inUV.xy;
}
