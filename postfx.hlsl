// Input is the game's encoded LDR image. Keep the display curve separate
// from highlight selection so comparing levels doesn't move the threshold.
sampler2D image : register(s0);
sampler2D detail : register(s1);
sampler2D cap : register(s2);
float4 control : register(c0); // xy texel offset, z threshold or fine weight, w soft knee
float4 grade : register(c1);   // xy: sky texel; zw: sky gain/contrast or finish strength/unused
float2 capTexel : register(c2); // joinSky only: inverse size of tile D

// Paired with StarUV's VS 1.1. Reproduce starfield.mat: stage 0
// MODULATE(texture, TFACTOR) and stage 1 MODULATEALPHA_ADDCOLOR.
// Base alpha is the Star-Loop mask, not the opacity of the nebula. Apply
// the two alpha factors once to light from the detail layer only.
float4 skyColor(float4 base, float2 uv1) {
    float4 stars = tex2D(detail, uv1);
    float coverage = base.a * lerp(1.0, stars.a, control.w);
    float3 c = saturate(base.rgb * control.rgb + coverage * stars.rgb);
    // Blend toward a cubic S-curve above 100%, reverse it below 100%.
    // Anchor black, middle gray and white. Keep a little slope at the
    // endpoints even at maximum contrast, before the independent gain.
    float3 bend = c * (1 - c) * (2 * c - 1);
    float3 contrasted = c + .9 * (grade.w - 1) * bend;
    return float4(saturate(contrasted * grade.z), base.a);
}

float4 sky(float2 uv0 : TEXCOORD0, float2 uv1 : TEXCOORD1) : COLOR0 {
    return skyColor(tex2D(image, uv0), uv1);
}

float3 bright(float2 uv) {
    float3 c = tex2D(image, uv).rgb;
    float peak = max(c.r, max(c.b, c.g));
    return c * smoothstep(control.z - control.w, control.z + control.w, peak);
}

float4 extract(float2 uv : TEXCOORD0) : COLOR0 {
    float2 d = control.xy;
    float2 e = float2(-d.x, d.y);
    // Threshold each tap first so small colored lights survive reduction.
    return float4((bright(uv+d) + bright(uv-d) + bright(uv+e) + bright(uv-e)) * .25, 1);
}

float4 tentSample(sampler2D src, float2 uv, float2 d) {
    float2 e = float2(-d.x, d.y);
    // Tent filter: give bright edges a smooth falloff across the coarser levels.
    return .25 * tex2D(src, uv)
        + .125 * (tex2D(src, uv+d.xy*float2(1,0)) + tex2D(src, uv-d.xy*float2(1,0))
                + tex2D(src, uv+d.xy*float2(0,1)) + tex2D(src, uv-d.xy*float2(0,1)))
        + .0625 * (tex2D(src, uv+d) + tex2D(src, uv-d) + tex2D(src, uv+e) + tex2D(src, uv-e));
}

float4 tent(float2 uv, float2 d) { return tentSample(image, uv, d); }

float4 skyBase(sampler2D src, float2 uv0, float2 texel) {
    // Cancel alternating texels in the nebula in texture space. Back off
    // at sharp features baked into the base. Soften DXT5 mask steps before
    // applying the mask, without blurring the independently tiled stars.
    float4 base = tex2D(src, uv0);
    float4 filtered = tentSample(src, uv0, texel);
    float3 delta = abs(filtered.rgb - base.rgb);
    float edge = max(delta.r, max(delta.g, delta.b));
    base.rgb = lerp(filtered.rgb, base.rgb, smoothstep(.035, .09, edge));
    base.a = lerp(base.a, filtered.a, control.w);
    return base;
}

float4 smoothSky(float2 uv0 : TEXCOORD0, float2 uv1 : TEXCOORD1) : COLOR0 {
    return skyColor(skyBase(image, uv0, grade.xy), uv1);
}

// Tile D projects both caps onto local XY. On A/B/C continue that exact
// projection across the shared ring (see research/sky_seams.py). Blend
// shaded samples, not UVs: interpolating across wraps smears the stars.
float4 joinSky(float2 uv0 : TEXCOORD0, float2 uv1 : TEXCOORD1, float3 local : TEXCOORD2) : COLOR0 {
    float2 uv = local.xy * float2(.00156052526, -.00155197640) + float2(.50122952, .5);
    float4 polar = skyColor(skyBase(cap, uv, capTexel), uv*5 - float2(0,4));
    float weight = smoothstep(305.0, 313.79837, abs(local.z));
    return lerp(smoothSky(uv0, uv1), polar, weight);
}

float4 reduce(float2 uv : TEXCOORD0) : COLOR0 {
    // 13 taps: include the four half-offset samples between the grid points.
    float2 d = .5 * control.xy;
    float2 e = float2(-d.x, d.y);
    return .5 * tent(uv,control.xy) + .125 * (tex2D(image, uv+d) + tex2D(image, uv-d)
                                 + tex2D(image, uv+e) + tex2D(image, uv-e));
}

float4 expand(float2 uv : TEXCOORD0) : COLOR0 {
    // Filter each coarse level before combining it with the next finer one.
    return lerp(tent(uv,control.xy), tex2D(detail, uv), control.z);
}

float4 seedMSAA(float2 uv : TEXCOORD0) : COLOR0 {
    return tex2D(image,uv);
}

float4 finish(float2 uv : TEXCOORD0) : COLOR0 {
    float3 c = tex2D(image, uv).rgb;
    float3 glow = tex2D(detail, uv).rgb;
    // Lift the faint outer halo more than the already bright center.
    // A shared divisor preserves the color of small, saturated lights.
    float peak = max(glow.r, max(glow.g, glow.b));
    c += grade.z * glow * (1 - c) / (.20 + peak);
    return float4(c, 1);
}
