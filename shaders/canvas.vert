#version 450
layout(location = 0) in vec3 position;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 bgra;
layout(location = 0) out vec2 coords;
layout(location = 1) out vec4 color;
layout(push_constant) uniform Draw {
    // EGE row vectors, stored row-major, copied into a column-major GLSL matrix.
    mat4 transform;
    vec4 tint;
} draw;
void main() {
    gl_Position = draw.transform * vec4(position, 1.0);
    coords = uv;
    color = bgra.bgra * draw.tint;
}
