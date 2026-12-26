#version 450
// Only use after the encoded SDR guest AND host Guide have both been composed.
// Output is linear scRGB, not HDR10 PQ and not suitable for an SDR swapchain.
layout(set=0,binding=0) uniform sampler2D encoded_composition;
layout(push_constant) uniform HDR { layout(offset=16) float paper_white_scale; } pc;
layout(location=0) out vec4 sc_rgb;
void main() {
    vec3 s = texelFetch(encoded_composition, ivec2(gl_FragCoord.xy), 0).rgb;
    vec3 linear = mix(pow((s+0.055)/1.055,vec3(2.4)),s/12.92,lessThanEqual(s,vec3(0.04045)));
    sc_rgb = vec4(linear * pc.paper_white_scale,1.0);
}
