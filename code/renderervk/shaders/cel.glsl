#version 450
layout(early_fragment_tests) in;

#ifdef CEL_MSAA
layout(set = 0, binding = 0) uniform sampler2DMS depthImage;
#else
layout(set = 0, binding = 0) uniform sampler2D depthImage;
#endif
layout(push_constant) uniform CelView {
    ivec4 bounds;
    vec4 projection;
    vec4 depthParams; // radius, depth sign, reciprocal depth offset
} view;
layout(location = 0) out vec4 color;

float reciprocalDepth(ivec2 pixel, int tap) {
    float d = texelFetch(depthImage, pixel, tap).r;
    return max(view.depthParams.z + view.depthParams.y * d, 0.000001);
}

// Compare the slopes on either side of the center pixel in a view-space
// section. Window depth is affine on a plane, including reversed Z.
bool contour(ivec2 p, ivec2 delta, float q, vec2 ray, float focal, int tap) {
    ivec2 lo = view.bounds.xy, hi = view.bounds.zw;
    if (any(lessThan(p - delta, lo)) || any(greaterThanEqual(p + delta, hi)))
        return false;
    float l = reciprocalDepth(p - delta, tap);
    float r = reciprocalDepth(p + delta, tap);
    float jump = ((q - l) - (r - q)) / q;
    if (abs(jump) < 0.00000025 || jump < -0.02) return false;
    if (jump >= 0.04) return true;
    float a = any(lessThan(p - 2*delta, lo)) ? q-l : l-reciprocalDepth(p - 2*delta, tap);
    float b = any(greaterThanEqual(p + 2*delta, hi)) ? r-q : reciprocalDepth(p + 2*delta, tap)-r;
    float weight = min(1.0, 2.0 * abs(jump) / max(abs(a-b)/q, 0.000001));
    vec2 slopes = vec2(a,b) * focal / view.depthParams.x;
    vec2 z = q - ray.x * slopes;
    vec2 scaled = slopes * (1.0 + ray.y * ray.y);
    vec2 len2 = scaled * slopes + z * z;
    float cosine = (scaled.x * slopes.y + z.x * z.y) * inversesqrt(len2.x * len2.y);
    return clamp(3.4 - 4.0 * cosine, 0.0, 1.0) * weight >= 0.5;
}

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int radius = int(view.depthParams.x);
    vec2 ray = (gl_FragCoord.xy - view.projection.zw) / view.projection.xy;
    int tap = 0;
    float q = reciprocalDepth(p, tap);
#ifdef CEL_MSAA
    // Keep the same sample position across the footprint to preserve planar slopes.
    for (int i = 1; i < textureSamples(depthImage); ++i) {
        float candidate = reciprocalDepth(p, i);
        if (candidate > q) {
            q = candidate;
            tap = i;
        }
    }
#endif
    if (!contour(p, ivec2(radius,0), q, ray, view.projection.x, tap) &&
        !contour(p, ivec2(0,radius), q, ray.yx, view.projection.y, tap))
        discard;
    color = vec4(0,0,0,1);
}
