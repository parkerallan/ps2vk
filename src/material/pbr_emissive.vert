#version 450

layout(location = 0) in vec4 inPos;
layout(location = 2) in vec4 inUV;

// Rewritten every frame as the helmet turns. Set 0, binding 6.
layout(set = 0, binding = 6) uniform Frame {
    mat4 mvp;        // the camera's matrix times model
    mat4 model;      // a rotation and a translation: turns the mesh's directions into the camera's
    mat4 irradiance; // the environment's light on a surface facing n, a direction of the mesh: irradiance * vec4(n, 1)
    vec4 eye;        // xyz: the direction to the camera, in the mesh's space; w: what a dielectric mirrors head on, 0.04
} frame;

// The material's factors, written by pvklCreateMaterialSet. Set 0, binding 5.
layout(set = 0, binding = 5) uniform Material {
    vec4 baseColorFactor;
    vec3 emissiveFactor;
    float metallicFactor;
    float roughnessFactor;
    float normalScale;
    float occlusionStrength;
    float alphaCutoff;
} material;

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUV;

// EMISSIVE, added: the emissive texture times the material's emissive factor.
void main()
{
    gl_Position = frame.mvp * vec4(inPos.xyz, 1.0);
    vColor = vec4(material.emissiveFactor * 0.5, 0.5);
    vUV = inUV.xy;
}
