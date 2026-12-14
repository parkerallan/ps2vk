#version 450

layout(location = 0) in vec4 inPos;
layout(location = 2) in vec4 inUV;

// Rewritten every frame as the helmet turns. Set 0, binding 6.
layout(set = 0, binding = 6) uniform Frame {
    mat4 mvp;        // the camera's matrix times model
    mat4 model;      // a rotation and a translation: turns the mesh's directions into the camera's
    mat4 irradiance; // the environment's light on a surface facing n, a direction of the mesh: irradiance * vec4(n, 1)
    vec4 eye;        // xyz: the direction to the camera, in the mesh's space; w: what a dielectric mirrors head on, 0.04
    vec4 sun;        // xyz: the direction to the sun, in the mesh's space
    vec4 sunLight;   // the sun's light on a surface facing the sun
} frame;

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUV;

// Alpha modes MASK and BLEND: the metal color texture's alpha, one color channel of what the surface
// mirrors, as is; the draw writes only the framebuffer's alpha.
void main()
{
    gl_Position = frame.mvp * vec4(inPos.xyz, 1.0);
    vColor = vec4(0.5, 0.5, 0.5, 1.0);
    vUV = inUV.xy;
}
