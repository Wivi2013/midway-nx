// midway-nx: the smoke, drawn into a smaller target (render/midway_smoke.cpp), laid over the scene. The target holds
// premultiplied colour and coverage, so ONE / INVSRCALPHA gives what the draws would have given one by one.
//   scale        1 / the smoke target's size      translate    its size
//   textureIndex the smoke (linear, clamped)      param0       the scene's depth (a slot), as the smoke's own shader reads it
//   param1       what that shader adds to a depth to have 1 / distance (times a constant)
// Where the scene's depth is even, a bilinear read. At the edge of something nearer or farther, only the smoke texels
// that lie at this pixel's depth count: no smoke of the background on a mast, no hole in the smoke around it.
#include "utility.hlsli"

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    Texture2D<float4> smoke = g_Textures[g_Push.textureIndex];
    Texture2D<float4> depth = g_Textures[asuint(g_Push.param0)];
    SamplerState smp = g_Samplers[g_Push.samplerIndex];
    float4 c = smoke.SampleLevel(smp, uv, 0);
    if (all(c == 0.0))
        discard;
    const float2 at = uv * g_Push.translate - 0.5;
    const float2 f = frac(at);
    const float2 p00 = (floor(at) + 0.5) * g_Push.scale;
    const float2 p11 = p00 + g_Push.scale;
    const float d = depth.SampleLevel(smp, uv, 0).x;
    const float4 d4 = float4(depth.SampleLevel(smp, p00, 0).x, depth.SampleLevel(smp, float2(p11.x, p00.y), 0).x,
                             depth.SampleLevel(smp, float2(p00.x, p11.y), 0).x, depth.SampleLevel(smp, p11, 0).x);
    const float4 off = abs(d4 - d);
    const float near = 0.1 * (d + g_Push.param1);
    [branch] if (any(off > near))
    {
        const float4 bilinear = float4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
        // The weight falls with the distance in depth; never all 0, so the least wrong texel decides if none fits.
        float4 w = (bilinear + 0.01) / (near * near * 0.01 + off * off + 1e-20);
        w /= dot(w, 1.0);
        c = w.x * smoke.SampleLevel(smp, p00, 0) + w.y * smoke.SampleLevel(smp, float2(p11.x, p00.y), 0) +
            w.z * smoke.SampleLevel(smp, float2(p00.x, p11.y), 0) + w.w * smoke.SampleLevel(smp, p11, 0);
    }
    return c;
}
