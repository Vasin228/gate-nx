#version 450 core
layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec4 inColor;
layout(std140, binding = 0) uniform VertexParams {
    vec4 scaleBias;
};
layout(location = 0) out vec4 varyingColor;
void main() {
    gl_Position = vec4(inPosition * scaleBias.xy + scaleBias.zw, 0.0, 1.0);
    varyingColor = inColor;
}
