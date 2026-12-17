// felho.mat: preserve the rotating layer's own UVs and vertex lighting.
// Replace the camera-normal texture lookup with distance from the *solid*
// center to this pixel's ray. At and beyond the solid limb it must be zero,
// even on a larger cloud mesh, at close range or well off the optical axis.
sampler2D cloudMap : register(s0);
float4 cloudCenter : register(c7); // eye space / solid radius; texture factor alpha
float4 cloudPS(float2 uv : TEXCOORD0, float3 eye : TEXCOORD1, float3 light : COLOR0) : COLOR0 {
    float r = length(cross(cloudCenter.xyz, normalize(eye)));
    float fade = 1 - smoothstep(.68, 1, r);
    return float4(tex2D(cloudMap,uv).rgb * light, cloudCenter.w * fade);
}
