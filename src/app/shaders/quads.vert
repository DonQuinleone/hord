#version 440

layout(location = 0) in vec4 corner;
layout(location = 1) in vec2 place;
layout(location = 2) in vec4 colour;
layout(location = 0) out vec2 at;
layout(location = 1) out vec4 tint;

layout(std140, binding = 0) uniform buf {
    mat4 matrix;
    vec2 sheet;
    float opacity;
};

void main() {
    at = place / sheet;
    tint = colour * opacity;
    gl_Position = matrix * corner;
}
