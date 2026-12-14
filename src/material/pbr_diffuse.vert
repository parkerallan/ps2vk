#version 450

layout(location = 0) in vec4 inPos;
layout(location = 2) in vec4 inUV;
layout(location = 7) in vec4 inMaterial; // occlusion, roughness, metallic from the textures, per vertex
// -1 for the back faces of a double-sided material: their normal points the other way.
layout(constant_id = 1) const float NORMAL_SIGN = 1.0;
layout(location = 8) in vec4 inNormal;   // the normal texture, per vertex, in the mesh's space

// Rewritten every frame as the helmet turns. Set 0, binding 6.
layout(set = 0, binding = 6) uniform Frame {
    mat4 mvp;        // the camera's matrix times model
    mat4 model;      // a rotation and a translation: turns the mesh's directions into the camera's
    mat4 irradiance; // the environment's light on a surface facing n, a direction of the mesh: irradiance * vec4(n, 1)
    vec4 eye;        // xyz: the direction to the camera, in the mesh's space; w: what a dielectric mirrors head on, 0.04
    vec4 sun;        // xyz: the unit direction to the sun, in the mesh's space
    vec4 sunLight;   // xyz: the sun's light on a surface facing the sun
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

// DIFFUSE, added: the base color lit by the environment's irradiance and the sun. A dielectric takes the
// light around its normal; a metal the light around the direction the surface mirrors.
void main()
{
    vec3 n = inNormal.xyz * NORMAL_SIGN;
    gl_Position = frame.mvp * vec4(inPos.xyz, 1.0);
    vec3 v = frame.eye.xyz;
    vec3 r = n * (2.0 * dot(n, v)) - v;
    float metallic = inMaterial.z * material.metallicFactor;
    // A dielectric takes the light around its normal, a metal the light around the direction the surface mirrors.
    vec3 towards = mix(n, r, metallic);
    vec3 light = (frame.irradiance * vec4(towards, 1.0)).xyz;
    // The sun, a directional light, on top of the environment's light.
    light = light + frame.sunLight.xyz * max(dot(towards, frame.sun.xyz), 0.0);
    // The texel's alpha holds the diffuse share, 1 - metallic * (1 - roughness), and its color the occlusion.
    // A vertex color holds up to twice white; brighter is cut there.
    vColor = vec4(min(material.baseColorFactor.xyz * light * 0.5, vec3(1.0)), 1.0);
    vUV = inUV.xy;
}
