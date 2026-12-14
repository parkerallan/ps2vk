#version 450

// A point of the flat sky image: x goes once around the camera, y from straight up (0) to straight down (1).
layout(location = 0) in vec4 inGrid;

// The camera's projection: the camera sits at the origin. Set 0, binding 1.
layout(set = 0, binding = 1) uniform Block {
    mat4 mvp;
} block;

layout(location = 1) out vec2 vUV;

const float PI = 3.14159265;
const float RADIUS = 10.0;

// Bends the image into a sphere around the camera. The image's middle column, where this sky has its sun,
// lies behind the camera, +z: the sun lights the side of the model the camera sees.
void main()
{
    float around = inGrid.x * 2.0 * PI;
    float up = (0.5 - inGrid.y) * PI;
    float level = cos(up); // how far the direction leans away from straight up or down
    vec3 direction = vec3(sin(around) * level, sin(up), -cos(around) * level);

    gl_Position = block.mvp * vec4(direction * RADIUS, 1.0);
    vUV = inGrid.xy;
}
