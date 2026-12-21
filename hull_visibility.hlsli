// Both the lit paint and the silver sun reflection use the same visibility.
float3 tentWeights(float offset) {
    float a=.5*(.5-offset)*(.5-offset), b=.5*(.5+offset)*(.5+offset);
    return float3(a,1-a-b,b);
}

// Smoothly interpolate 3x3 comparisons, never prefilter the stored depths.
// u.w = texel size. Depth and lateral distance use the same local scale.
float softShadow(sampler2D map,float3 p,float3 n,float3 sunDir,float4 u,float4 v) {
    float d=u.w;
    float2 st=.5+.5*d+float2(dot(p,u.xyz),-dot(p,v.xyz));
    float depth=.5-dot(p,sunDir);
    float bias=d*(1.6+3*(1-saturate(dot(n,sunDir))))+.00045;
    float2 f=frac(st/d)-.5;
    float2 base=st-f*d;
    float3 wx=tentWeights(f.x), wy=tentWeights(f.y);
    float shadow=0;
    [unroll] for (int j=0;j<3;j++) {
        [unroll] for (int i=0;i<3;i++) {
            float stored=tex2D(map,base+float2(i-1,j-1)*d).w;
            shadow+=wx[i]*wy[j]*smoothstep(bias,bias+d,depth-stored);
        }
    }
    return shadow;
}
