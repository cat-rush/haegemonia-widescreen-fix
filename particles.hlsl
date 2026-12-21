// The private surface contains positive camera-space hull Z, zero for sky.
float4 softDepth(float3 eye : TEXCOORD2) : COLOR0 {
    return eye.zzzz;
}

sampler2D sprite : register(s0);
sampler2D hullZ : register(s1);
float4 fade : register(c0); // inverse distance, fade RGB, vertex alpha in RGB, texture-only alpha
float4 screen : register(c1); // projection scales and offsets in normalized texture space

float4 particle(float4 color,float2 uv,float2 pixel,float z) {
    float hull=tex2D(hullZ,pixel).r;
    float visibility=hull>0 ? smoothstep(0,1,(hull-z)*fade.x) : 1;
    float4 texel=tex2D(sprite,uv);
    float4 result=texel*color;
    result.rgb*=lerp(1,color.a,fade.z);
    // SRCALPHA paths already multiply RGB by A in the blender. ONE paths
    // (premultiplied or additive) need the factor applied to RGB here too.
    // DOAdditive uses texture alpha only for its native >0 cutout.
    result.a=lerp(result.a*visibility,texel.a,fade.w);
    result.rgb*=lerp(1,visibility,fade.y);
    return result;
}

float4 softQuad(float4 color:COLOR0,float2 uv:TEXCOORD0,float3 pos:TEXCOORD1) : COLOR0 {
    return particle(color,uv,pos.xy/pos.z,pos.z);
}
float4 softWorld(float4 color:COLOR0,float2 uv:TEXCOORD0,float3 eye:TEXCOORD1) : COLOR0 {
    return particle(color,uv,screen.zw+screen.xy*eye.xy/eye.z,eye.z);
}
