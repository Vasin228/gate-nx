#version 450 core
layout(location = 0) in vec2 texcoord;
layout(location = 1) in vec3 color;
layout(binding = 0) uniform sampler2D checker;
layout(location = 0) out vec4 outColor;
void main() {
    outColor = vec4(texture(checker, texcoord).rgb * color, 1.0);
}
