#version 450

// Maps smooth iteration counts through the palette LUT. Kept separate from the
// compute pass so a palette change is a re-colour, not a re-iterate.

layout(location = 0) in vec2 texCoord;
layout(location = 0) out vec4 fragColor;

layout(binding = 0) uniform sampler2D iterationImage;
layout(binding = 1) uniform sampler1D paletteImage;

layout(push_constant) uniform Push {
    float iterationsPerCycle;
    float paletteOffset;
} pc;

void main() {
    const float iterations = texture(iterationImage, texCoord).r;

    if (iterations < 0.0) {
        fragColor = vec4(0.0, 0.0, 0.0, 1.0);  // Interior.
        return;
    }

    // Sampler address mode is REPEAT, so the coordinate wraps on its own.
    const float t = iterations / pc.iterationsPerCycle + pc.paletteOffset;
    fragColor = vec4(texture(paletteImage, t).rgb, 1.0);
}
