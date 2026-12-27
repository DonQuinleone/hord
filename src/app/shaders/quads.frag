#version 440

layout(location = 0) in vec2 at;
layout(location = 1) in vec4 tint;
layout(location = 0) out vec4 result;
layout(binding = 1) uniform sampler2D glyphs;

void main() {
    result = texture(glyphs, at) * tint;
}
