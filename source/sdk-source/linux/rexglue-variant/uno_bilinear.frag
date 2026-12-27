#version 450
#extension GL_GOOGLE_include_directive : require
#include "uno_accessibility.glsl"

layout(set=0, binding=0) uniform texture2D guest_image;
layout(set=0, binding=1) uniform sampler guest_sampler;
layout(push_constant) uniform Bilinear {
    layout(offset=16) ivec2 output_offset;
    layout(offset=24) vec2 output_size_inv;
    layout(offset=32) uint access_flags;
} pc;
layout(location=0) out vec4 painted;
#ifdef UNO_DITHER
#include "uno_bilinear_dither_table.glsl"
#endif

void main() {
    uvec2 pixel = uvec2(ivec2(gl_FragCoord.xy) - pc.output_offset);
    vec2 uv = (vec2(pixel) + 0.5) * pc.output_size_inv;
    vec3 rgb = textureLod(sampler2D(guest_image, guest_sampler), uv, 0.0).rgb;
    if (pc.access_flags != 0u)
        rgb = uno_accessibility_rgb(rgb, int(pc.access_flags & 3u), (pc.access_flags & 4u) != 0u);
#ifdef UNO_DITHER
    uvec2 dither_xy = pixel & 15u;
    rgb = clamp(rgb + uintBitsToFloat(uno_dither_bits[dither_xy.y * 16u + dither_xy.x]), 0.0, 1.0);
#endif
    painted = vec4(rgb, 1.0);
}
