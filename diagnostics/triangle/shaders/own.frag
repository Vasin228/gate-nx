#version 450 core
layout(location = 0) in vec4 varyingColor;
layout(std140, binding = 1) uniform FragmentParams {
    vec4 gain;
};
layout(location = 0) out vec4 outColor;
void main() {
    outColor = varyingColor * gain;
}
