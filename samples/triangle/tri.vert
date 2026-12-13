#version 450

layout(location = 0) in vec4 inPos;
layout(location = 1) in vec4 inColor;

// Written every frame into the uniform buffer: where the triangle is this
// frame, as a translation in a column-major mat4 (four columns of 16 bytes).
// The draw reads the buffer when the command buffer is submitted.
layout(set = 0, binding = 0) uniform Block {
    mat4 mvp;
} block;

layout(location = 0) out vec4 vColor;

void main()
{
    gl_Position = block.mvp * inPos;
    vColor = inColor;
}
