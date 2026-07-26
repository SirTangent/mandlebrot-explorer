#version 450

// Three vertices covering the whole viewport, generated from gl_VertexIndex so
// no vertex buffer or input state is needed.

layout(location = 0) out vec2 texCoord;

void main() {
    texCoord = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    gl_Position = vec4(texCoord * 2.0 - 1.0, 0.0, 1.0);
}
