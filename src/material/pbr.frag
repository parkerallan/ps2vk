#version 450

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vUV;
// BINDING: the texture of the material set the build compiles this file for.
layout(set = 0, binding = BINDING) uniform sampler2D tex;

layout(location = 0) out vec4 outColor;

// GS modulate: the texture times the color the vertex shader computed.
void main()
{
    vec4 color = texture(tex, vUV) * vColor;
#ifdef MASK
    // Alpha mode MASK: tools/meshc wrote alpha 0 into the texels the cutoff drops.
    if (color.a < MASK)
        discard;
#endif
    outColor = color;
}
