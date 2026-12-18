#version 450
layout(binding = 0, set = 0) uniform sampler2D albedo;
layout(location = 0) in vec2 coords;
layout(location = 1) in vec4 color;
layout(location = 0) out vec4 fragment;
void main() {
    vec4 c = texture(albedo, coords) * color;
    if (c.a <= 0.0) discard;
    // Premultiplied target, including when drawing onto a transparent canvas.
    fragment = vec4(c.rgb * c.a, c.a);
}
