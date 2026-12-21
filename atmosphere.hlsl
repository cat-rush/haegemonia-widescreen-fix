// Replaces the planet's ONE/ONE pass. Coordinates are relative to its center,
// in units of its solid radius, with the same axes as the proxy sphere.
row_major float4x4 toClip : register(c0); // VS: planet units to clip
float4 camera : register(c4);             // PS: local camera position, inner haze gain
float4 sun : register(c5);                // PS: direction toward light, strength
float4 tint : register(c6);               // PS: planet tint, halo thickness

struct Shell { float4 clip : POSITION; float3 local : TEXCOORD0; };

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

Shell shellVS(float3 p : POSITION) {
    Shell o;
    // Only use the shell for coverage. Its silhouette should be outside
    // the visible halo, even for an off-axis perspective camera.
    o.local = normalize(p) * 1.12;
    o.clip = mul(float4(o.local, 1), toClip);
    return o;
}

float4 shellPS(float3 local : TEXCOORD0) : COLOR0 {
    float3 V = normalize(camera.xyz - local);
    // Closest point to the center on this pixel's ray. In particular,
    // the brightest rim belongs at the solid horizon, not the proxy edge.
    // Project the nearby shell point, not the distant camera, for precision.
    float3 closest = local - V * dot(local, V);
    float r = length(closest);
    float mu = sqrt(saturate(1 - r*r));
    float3 N = normalize(closest + V * mu);
    float fresnel = saturate(1 - mu);
    float haze = pow(fresnel, 2.4);
    float rim = pow(fresnel, 7.0);
    float altitude = max(0, r-1) / max(tint.w, .001);
    // Feather the faint tail gradually into space. Even at maximum
    // thickness the fade ends at radius 1.11, inside the 1.12 proxy.
    float outer = exp2(-4 * altitude) * (1 - smoothstep(.40, 1.10, altitude));
    float lit = smoothstep(-.18, .65, dot(N, sun.xyz));
    float forward = pow(saturate(dot(-V, sun.xyz)), 4);
    // Broaden the sunlit band over the disc without changing the existing
    // limb or exterior (mu == 0 there). Keep the center and night side clear.
    float inner = smoothstep(.60, .98, r) * smoothstep(0, .30, mu);
    float3 color = tint.rgb * (.42 * haze + .58 * rim + camera.w * inner);
    float3 glow = color * outer * lit * sun.w * (1 + .35 * forward);

    // Use one phase for the whole planet, including close, off-axis views.
    // Boost forward scatter near eclipse and blend the crescent into
    // daylight scattering from quarter to full phase.
    float phase = dot(normalize(camera.xyz), sun.xyz);
    float front = smoothstep(0, .82, phase);
    glow *= 1 + .12 * forward * smoothstep(.85, 1, -phase);

    // Path through a thin dense layer of height h. Rationalize the near
    // half-chord sqrt(mu² + D) - mu to avoid cancellation. Remove the
    // overhead column already represented by the surface and normalize
    // at the tangent. Outside the disc use the same feathered tail as above.
    float h = .22 * tint.w;
    float D = h * (2 + h);
    float path = D / (sqrt(mu*mu + D) + mu);
    float column = saturate((path - h) / (sqrt(D) - h));
    float gain = 3.6 * camera.w;
    float hazeDepth = column * (1 + gain) / (1 + gain * column);
    // Feather the lit rim inward. Both curves reach one at the horizon,
    // so the gradient joins the outer glow without a second bright band.
    float inward = pow(saturate(r), 6.0);
    hazeDepth = lerp(hazeDepth, 1, .60 * camera.w * inward);

    // Evaluate sunlight partway up the layer rather than on the ground.
    // The air above a grazing ray still sees the sun at the terminator.
    float3 air = closest + V * sqrt(mu*mu + .5 * D);
    float daylight = smoothstep(-.30, .30, dot(air, sun.xyz));
    // Double the daylight contribution before extinction. The phase blend
    // below fades the boost out as the planet turns toward quarter phase.
    float3 diffuse = tint.rgb * (2 * sun.w * outer * daylight * hazeDepth * (.34 + .10 * phase*phase));
    // ONE / INVSRCALPHA: attenuate some existing light as the column
    // brightens. Zero intensity and the unlit hemisphere stay transparent.
    float extinction = .38 * max(diffuse.r, max(diffuse.g, diffuse.b));
    return lerp(float4(glow, 0), float4(diffuse, extinction), front);
}
