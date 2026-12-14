#version 450

layout(location = 0) in vec4 inPos;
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

// Opaque, draw 1: the environment texture in the direction the surface mirrors, as is. The camera
// looks down -z, so the reflection vector, turned into the camera's space, indexes a sphere map.
void main()
{
    vec3 n = inNormal.xyz * NORMAL_SIGN;
    gl_Position = frame.mvp * vec4(inPos.xyz, 1.0);
    vec3 v = frame.eye.xyz;
    float nv = dot(n, v);
    vec3 r = (frame.model * vec4(n * (nv + nv) - v, 0.0)).xyz;
    float z = r.z + 1.0;
    float m = 0.5 * inversesqrt(r.x * r.x + r.y * r.y + z * z + 0.0001);
    vUV = vec2(0.5 + r.x * m, 0.5 - r.y * m);
    vColor = vec4(0.5, 0.5, 0.5, 0.5);
}
