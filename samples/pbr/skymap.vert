#version 450

// A point of the grid map_grid() makes. xy: the place in the sphere map; zw: the sky image's coordinate there.
layout(location = 0) in vec4 inGrid;

layout(location = 1) out vec2 vUV;

// The sky into the environment: the grid is in the sphere map's own coordinates.
void main()
{
    gl_Position = vec4(inGrid.xy, 0.5, 1.0);
    vUV = inGrid.zw;
}
