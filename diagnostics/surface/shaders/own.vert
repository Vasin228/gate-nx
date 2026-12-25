#version 450 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec3 tint;
layout(std140, binding = 0) uniform Transform {
    mat4 clipFromModel;
};
layout(location = 0) out vec2 texcoord;
layout(location = 1) out vec3 color;
void main() {
    gl_Position = clipFromModel * vec4(position, 1.0);
    texcoord = uv;
    color = tint;
}
