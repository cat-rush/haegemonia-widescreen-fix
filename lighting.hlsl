// Steam BigShip combined pass. FFP supplies UV0, eye normal and eye position.
#include "hull_visibility.hlsli"
sampler2D paintMap : register(s0);
sampler2D specMap : register(s2);
sampler2D shadowMap : register(s3);
sampler2D viewMap : register(s4);
float4 sunEye : register(c0);   // toward the light, debug masks flag
float4 direct : register(c1);   // material * incident diffuse, original factor alpha
float4 ambient : register(c2);  // bounded ambient, local effect fade
float4 origin : register(c3);   // section center in eye space, inverse diameter
float4 axisX : register(c4);    // orthonormal light axes, texel size in w
float4 axisY : register(c5);
float4 depthAxis : register(c6);
float4 emission : register(c7);
float4 extra0 : register(c8);     // eye position (w=1) or direction to light (w=0)
float4 color0 : register(c9);
float4 falloff0 : register(c10);  // constant, linear, quadratic, range
float4 extra1 : register(c11);
float4 color1 : register(c12);
float4 falloff1 : register(c13);

float4 lightCapture(float3 n:TEXCOORD1, float3 eye:TEXCOORD2) : COLOR0 {
    float z = .5 + dot(eye-origin.xyz,depthAxis.xyz)*origin.w;
    return float4(normalize(n),z);
}

// Reproduce the paint alpha emission and the separate native specular term.
// Retain some native illumination for secondary lights and vertex shading.
float3 extraDiffuse(float3 n,float3 eye,float4 source,float3 rgb,float4 falloff) {
    float3 delta=source.xyz-eye*source.w;
    float d2=max(dot(delta,delta),1e-8);
    float d=sqrt(d2);
    float attenuation=rcp(max(dot(falloff.xyz,float3(1,d,d2)),1e-5));
    return rgb*saturate(dot(n,delta)*rsqrt(d2))*attenuation*step(d,falloff.w);
}

float4 shade(float2 uv, float3 eye,float3 n, float3 lit, float3 spec, float visibility, float ao) {
    float4 paint = tex2D(paintMap,uv);
    float3 diffuse = direct.rgb * saturate(dot(n,sunEye.xyz));
    float3 secondary=0;
#ifndef HG_SINGLE_LIGHT
    secondary=extraDiffuse(n,eye,extra0,color0.rgb,falloff0)+extraDiffuse(n,eye,extra1,color1.rgb,falloff1);
#endif
    float3 irradiance = emission.rgb + ambient.rgb*ao + diffuse*visibility + secondary;
    float3 base = paint.rgb * saturate(lerp(lit,saturate(irradiance),.8) + paint.a);
    return float4(base + spec * tex2D(specMap,uv).rgb * visibility, direct.w);
}

float4 lightForward(float2 uv:TEXCOORD0, float3 normal:TEXCOORD1, float3 eye:TEXCOORD2,
                  float3 lit:COLOR0, float3 spec:COLOR1) : COLOR0 {
    return shade(uv,eye,normalize(normal),lit,spec,1,1);
}

// Each sample is in units of one section diameter. Positive dot product
// means the neighbor lies above the receiver's tangent plane. Reject clear
// texels, remote surfaces and nearly coplanar neighbors.
float obscurance(float2 uv, float2 offset, float z, float3 n) {
    float4 q = tex2D(viewMap,uv+offset);
    float3 delta = float3(offset.x,-offset.y,q.w-z);
    float above = saturate((dot(delta,n)-.003)*42);
    float range = saturate(1-dot(delta,delta)*80);
    // Smoothed normals can tilt across a flat triangle. Require a real
    // foreground depth step too, including a half-float precision margin.
    return above*range*(1-.40*saturate(dot(q.xyz,n)))*saturate((z-q.w-.002)*160);
}

float4 lightLocal(float2 uv:TEXCOORD0, float3 normal:TEXCOORD1, float3 eye:TEXCOORD2,
                  float3 lit:COLOR0, float3 spec:COLOR1) : COLOR0 {
    float3 n = normalize(normal);
    float3 p = (eye-origin.xyz)*origin.w;
    float d = axisX.w;
    float shadow=0,occ=0;
#ifndef HG_AO_ONLY
    shadow=softShadow(shadowMap,p,n,sunEye.xyz,axisX,axisY);
#endif
#ifndef HG_SHADOW_ONLY
    float2 screen = .5+.5*d + float2(p.x,-p.y);
    float z = p.z+.5;
    // Use normalized offsets so the AO radius stays constant across shadow resolutions.
    float2 r = float2(5.0/256.0,0);
    occ = .25*(obscurance(screen,r,z,n)+obscurance(screen,-r,z,n)
                   + obscurance(screen,r.yx,z,n)+obscurance(screen,-r.yx,z,n));
#endif
    float valid = ambient.w*(1-smoothstep(.43,.49,length(p)));
    float visibility = 1-.7*shadow*valid;
    float ao = 1-.85*occ*valid;
    if (sunEye.w > 0) return float4(shadow*valid,occ*valid,saturate(dot(n,sunEye.xyz)),1);
    return shade(uv,eye,n,lit,spec,visibility,ao);
}
