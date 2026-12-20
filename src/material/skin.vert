#version 450

layout(location = 0) in vec4 inPos;
layout(location = 2) in vec4 inUV;
layout(location = 4) in vec4 inJoints;  // 4 indices into the mesh's joint list
layout(location = 5) in vec4 inWeights; // the weight of each, adding up to 1

// Fixed when the draw is recorded. 80 bytes.
layout(push_constant) uniform Push {
    mat4 mvp;   // projection times view times the model's place
    vec4 color; // times the texture: 1 leaves the texture as is
} pc;

// The mesh's joint matrices, written by pvklWriteSkinMatrices. Set 0, binding 1.
layout(set = 0, binding = 1) uniform Joints {
    mat4 joints[16];
} skin;

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUV;

// Each joint moves the vertex by its matrix; the four results are mixed by the weights.
void main()
{
    vec4 p = vec4(inPos.xyz, 1.0);
    vec4 skinned = skin.joints[int(inJoints.x)] * p * inWeights.x
                 + skin.joints[int(inJoints.y)] * p * inWeights.y
                 + skin.joints[int(inJoints.z)] * p * inWeights.z
                 + skin.joints[int(inJoints.w)] * p * inWeights.w;
    gl_Position = pc.mvp * vec4(skinned.xyz, 1.0);
    // The GS takes a vertex color of 0.5 as 1: texel times color / 0x80.
    vColor = pc.color * 0.5;
    vUV = inUV.xy;
}
