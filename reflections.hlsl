// Reuse the game's fixed-function position transform and generated eye-space
// normal/position. Rotate directions back into the world's rigid view basis.
row_major float4x4 view : register(c0);
float4 sun : register(c4);        // world direction, highlight strength (zero without light)
float4 material : register(c5);   // intensity, Fresnel, roughness, gloss gain
float4 environment : register(c6); // sky gain, paint available, inverse peak limit
float4 tint[4] : register(c7);    // system sky RGB per section
sampler2D glossMap : register(s0);
sampler2D tileA : register(s1);
sampler2D tileB : register(s2);
sampler2D tileC : register(s3);
sampler2D tileD : register(s4);
sampler2D paint : register(s5);

// Approximate the system's light field with four overlapping directional
// lobes. Smooth projections avoid seams; these aren't literal cubemap faces.
float3 probe(sampler2D tile, float4 info, float2 direction) {
    return tex2D(tile,.5 + .46 * direction).rgb * info.rgb;
}

float3 reflectedSky(float3 R, float rough) {
    float4 w = saturate(.5 + .5 * float4(R.x,R.z,-R.x,-R.z));
    w *= w;
    w *= lerp(w*w,1.0.xxxx,rough*rough);
    w /= dot(w,1.0.xxxx);
    return w.x * probe(tileA,tint[0],float2(-R.z,R.y))
         + w.y * probe(tileB,tint[1],R.xy)
         + w.z * probe(tileC,tint[2],R.zy)
         + w.w * probe(tileD,tint[3],float2(-R.x,R.y));
}

// viz.mat: sampler 0 is the planet surface. Its alpha is the original
// specular level, independent of the cloud and city-light textures.
float4 waterPS(float2 uv : TEXCOORD0, float3 normal : TEXCOORD1, float3 position : TEXCOORD2) : COLOR0 {
    float mask = tex2D(glossMap,uv).a;
    float3 N = normalize(mul((float3x3)view,normal));
    float3 V = normalize(mul((float3x3)view,-position));
    float nl = saturate(dot(N,sun.xyz));
    float nv = saturate(dot(N,V));
    // The brightest water faces halfway between the camera and sun.
    // Peak-normalized GGX profile with a softer skirt from rougher facets.
    float3 H = V + sun.xyz;
    float nh = saturate(dot(N,H) * rsqrt(max(dot(H,H),1e-6)));
    // Scale squared angular distance by 1/4 to double both core and skirt width.
    float slope = .25 * (1 - nh*nh);
    // Uniform roughness leaves surface detail to the original texture.
    const float roughness = .16;
    const float a2 = roughness*roughness;
    float core = a2 / (a2 + (1-a2)*slope);
    float glint = .72*core*core + .16*exp2(-18*slope);
    float visibility = smoothstep(0,.18,nl)*smoothstep(0,.10,nv);
    float white = sun.w * mask * visibility * glint;
    return float4(white.xxx,0);
}

#include "hull_visibility.hlsli"
sampler2D shadowMap : register(s6);
float4 sunEye : register(c11); // xyz direction, w local shadow fade
float4 origin : register(c12);
float4 axisX : register(c13);
float4 axisY : register(c14);

float4 hullColor(float2 uv,float3 normal,float3 position,float3 litDiffuse,float visibility) {
    float3 mask = saturate(tex2D(glossMap,uv).rgb * material.w);
    float gloss = dot(mask,float3(.299,.587,.114));
    float rough = saturate(material.z + .45 * (.5-gloss));
    float3 N = normalize(mul((float3x3)view,normal));
    float3 V = normalize(mul((float3x3)view,-position));
    float3 R = reflect(-V,N);
    float grazing = pow(1-saturate(abs(dot(N,V))),3);
    float3 sky = reflectedSky(R,rough);
    // Bound the indirect term before the display curve. Using one scale
    // preserves sky hue and keeps the separate solar highlights unrestricted.
    float peak = max(sky.r,max(sky.g,sky.b));
    float scale = rcp(max(1,peak*environment.z));
    sky *= scale;
    peak *= scale;
    float3 radiance = sky * (1.48 / (.15 + peak));
    // INVDESTCOLOR has the most headroom on dark panels. Keep those panels
    // dark: use the native diffuse lighting before the texture's emissive
    // alpha is added, plus the per-pixel orientation to the main light.
    float diffuse = saturate(dot(litDiffuse,float3(.299,.587,.114)));
    float incidence = saturate(dot(N,sun.xyz));
    float hasSun = step(.5,dot(sun.xyz,sun.xyz));
    float day = sqrt(incidence) * (.25 + .75 * sqrt(diffuse));
    float exposure = .06 + .94 * lerp(diffuse,day,hasSun);
    // Let the sky tint the metal, keeping the brightest value range for
    // silver sun-facing panels and the moving specular core.
    float3 sheen = environment.x * radiance * exposure * (.82 + 2.6 * material.y * grazing) * (1-.53*rough);
    float alignment = saturate(dot(R,sun.xyz));
    float sharpness = exp2(9 - 5.5*rough);
    float glint = pow(alignment,sharpness) + .38*pow(alignment,sharpness*.11);
    float3 light = glint * saturate(4*incidence) * sun.w * (3.45-2.25*rough);

    // A broad, directional shoulder survives a distant ship's small pixel
    // footprint. Preserve shadow contrast, painted seams and emissive lamps.
    float4 base = tex2D(paint,uv);
    float panel = smoothstep(.025,.40,dot(base.rgb,float3(.299,.587,.114)));
    float edge = material.y * grazing * smoothstep(0,.45,incidence);
    float shoulder = smoothstep(.36,1,incidence) * incidence + 1.65*edge;
    float metal = environment.y * panel * (1-base.a) * shoulder * (1-.65*rough);
    light += float3(1,.975,.94) * (3.15 * sun.w * metal);
    // Hue comes mostly from the environment, not the tint in the gloss map.
    float3 weight = lerp(sqrt(mask),sqrt(gloss).xxx,.7);
    return float4(material.x * weight * (sheen + light*visibility),0);
}

float4 hullPS(float2 uv:TEXCOORD0,float3 n:TEXCOORD1,float3 eye:TEXCOORD2,float3 lit:COLOR0) : COLOR0 {
    return hullColor(uv,n,eye,lit,1);
}

float4 hullLitPS(float2 uv:TEXCOORD0,float3 n:TEXCOORD1,float3 eye:TEXCOORD2,float3 lit:COLOR0) : COLOR0 {
    float3 p=(eye-origin.xyz)*origin.w;
    float valid=sunEye.w*(1-smoothstep(.43,.49,length(p)));
    float visibility=1-.7*valid*softShadow(shadowMap,p,normalize(n),sunEye.xyz,axisX,axisY);
    return hullColor(uv,n,eye,lit,visibility);
}
