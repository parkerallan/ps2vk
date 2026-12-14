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

// Opaque, draws 2 to 4: one color channel of the pixel times what the surface mirrors of the channel, Cd * (1 - As).
// Texel alpha: 1 - the metal's red, green or blue. Vertex alpha: 1 - what a dielectric mirrors, Schlick's Fresnel term.
void main()
{
    vec3 n = inNormal.xyz * NORMAL_SIGN;
    gl_Position = frame.mvp * vec4(inPos.xyz, 1.0);
    float nv = dot(n, frame.eye.xyz);
    float f = 1.0 - max(nv, 0.0);
    float f2 = f * f;
    float weight = frame.eye.w + f2 * f2 * f;
    weight = weight * (1.0 - inMaterial.z * material.metallicFactor);
    weight = weight * (1.0 - inMaterial.y * material.roughnessFactor);
    weight = weight * (1.0 + material.occlusionStrength * (inMaterial.x - 1.0));
    vColor = vec4(0.0, 0.0, 0.0, 1.0 - min(weight, 1.0));
    vUV = inUV.xy;
}
