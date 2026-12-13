// Source of two cooked fixtures committed beside it. reflection_fixture.vshlib is the v1.2.0
// compatibility fixture and stays as cooked by vshaderc v1.2.0:
//
//   vshaderc build --shader_root tests/assets --out tests/assets/reflection_fixture.vshlib \
//                  --targets spirv reflection_fixture.slang
//
// reflection_fixture_1_2_1.vshlib is cooked with vshaderc v1.2.1:
//
//   vshaderc build --shader_root tests/assets -o tests/assets/reflection_fixture_1_2_1.vshlib --targets spirv,wgsl reflection_fixture.slang
//
// The shader gives test_shader_reflection.cpp a binding table small enough to write out by hand.
// It covers one descriptor of each kind the mirror maps: a sampled texture, a separate sampler,
// a storage image, a constant buffer and a read-only structured buffer, plus a [numthreads] that
// the mirror carries as localSize. The keyword produces two variants, which makes per-variant
// reflection and the cooker's dead-stripping testable: t_Extra is referenced only when
// EXTRA_TEXTURE is 0.
import vsh;

[VshKeyword("EXTRA_TEXTURE", "bool", "permute", "global")]
void __vsh_meta() {}

#ifndef EXTRA_TEXTURE
#define EXTRA_TEXTURE 0
#endif

struct Params
{
    float4 scale;
    uint2  extent;
};

[[vk::binding(0, 0)]] ConstantBuffer<Params> u_Params;
[[vk::binding(1, 0)]] Texture2D              t_Source;
[[vk::binding(2, 0)]] SamplerState           s_Linear;
[[vk::binding(3, 0)]] StructuredBuffer<uint> b_Indices;
[[vk::binding(4, 0)]] [format("rgba32f")] RWTexture2D<float4> u_Dst;
// The gate is inverted on purpose, so that the base variant (every keyword 0) carries t_Extra.
// The v1.2.0 cooker reflects only the base variant, so the opposite gating hides the extra
// binding in every variant. See test_shader_reflection.cpp.
#if !EXTRA_TEXTURE
[[vk::binding(5, 0)]] Texture2D t_Extra;
#endif

[shader("compute")]
[numthreads(8, 4, 1)]
void computeMain(uint3 tid: SV_DispatchThreadID)
{
    if (tid.x >= u_Params.extent.x || tid.y >= u_Params.extent.y)
        return;

    const float2 uv = (float2(tid.xy) + 0.5f) / float2(u_Params.extent);
    float4       c  = t_Source.SampleLevel(s_Linear, uv, 0.0f) * u_Params.scale;
    c.w += float(b_Indices[tid.x]);
#if !EXTRA_TEXTURE
    c += t_Extra.SampleLevel(s_Linear, uv, 0.0f);
#endif
    u_Dst[tid.xy] = c;
}
