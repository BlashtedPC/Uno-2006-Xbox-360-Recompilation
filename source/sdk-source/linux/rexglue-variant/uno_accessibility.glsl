#ifndef UNO_ACCESSIBILITY_GLSL
#define UNO_ACCESSIBILITY_GLSL

// UNO Windows D3D12 presenter palette remap, recovered from its shipped
// shader arithmetic. Input/output RGB use the SDR encoded domain, not
// linear light. Do not apply to decoded sRGB texture samples unless the
// caller converts to encoded RGB first, or to scene-linear/HDR values.
// Mode 1 deuteranopia, 2 protanopia, 3 tritanopia; 0 bypasses remapping.
const vec2 uno_sector_shape[4] = vec2[4](
    vec2(.35,1.666667), vec2(1.10,1.428572),
    vec2(2.45,.8), vec2(4.30,.666667));

const vec3 uno_palette_base[12] = vec3[12](
    vec3(.93,.61,.77),vec3(.95,.99,.20),vec3(.13,.70,.45),vec3(.11,.16,.71),
    vec3(.86,.15,.19),vec3(.91,.97,.11),vec3(.09,1,.76),vec3(.08,.14,.98),
    vec3(.89,.23,.17),vec3(.98,.99,.07),vec3(.14,.97,.31),vec3(.19,.10,.62));
const vec3 uno_palette_slope[12] = vec3[12](
    vec3(.02,.38,-.57),vec3(-.82,-.29,.25),vec3(-.02,-.54,.26),vec3(.82,.45,.06),
    vec3(.05,.82,-.08),vec3(-.82,.03,.65),vec3(-.01,-.86,.22),vec3(.78,.01,-.79),
    vec3(.09,.76,-.10),vec3(-.84,-.02,.24),vec3(.05,-.87,.31),vec3(.70,.13,-.45));

float uno_smooth_unit(float u) {
    u = clamp(u,0.0,1.0);
    return u*u*(3.0-2.0*u);
}

vec3 uno_accessibility_rgb(vec3 rgb, int mode, bool high_contrast) {
    // Match Windows combined pipeline's clamp vs color-only bypass.
    mode = high_contrast ? clamp(mode,0,3) : (mode>=1 && mode<=3 ? mode : 0);
    if (mode != 0) {
        float lo = min(min(rgb.r,rgb.g),rgb.b);
        float hi = max(max(rgb.r,rgb.g),rgb.b);
        float chroma = hi-lo;
        float divisor = max(chroma,.001);
        float hue;
        if (rgb.r == hi) {
            hue = (rgb.g-rgb.b)/divisor;
            if (hue < 0.0) hue += 6.0;
        } else if (rgb.g == hi) {
            hue = (rgb.b-rgb.r)/divisor+2.0;
        } else {
            hue = (rgb.r-rgb.g)/divisor+4.0;
        }
        int sector = hue < 1.0 ? 0 : (hue < 2.0 ? 1 : (hue < 4.0 ? 2 : 3));
        int index = (mode-1)*4+sector;
        vec2 shape = uno_sector_shape[sector];
        float h = uno_smooth_unit((hue-shape.x)*shape.y);
        vec3 tint = uno_palette_base[index] + h*uno_palette_slope[index];
        vec3 mapped = lo+chroma*tint;
        float weight = uno_smooth_unit((chroma-.06)*4.545455);
        rgb = rgb+weight*(mapped-rgb);
    }
    if (high_contrast)
        rgb = clamp((rgb-.5)*1.35+.5,0.0,1.0);
    return rgb;
}
#endif
