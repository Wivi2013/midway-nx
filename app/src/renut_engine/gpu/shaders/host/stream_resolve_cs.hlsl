// midway-nx (2026-12-27, midway_renut_stream_resolves): an 8_8_8_8 resolve destination the game reads as a vertex stream
// (Midway's waves), written as that stream: each guest texel's 32-bit word at its place in guest memory (tiled as
// TiledOffset2D in texture_layout.cpp, 4 bytes a texel, or linear), its byte order already undone as ConvertVertices does.
//   set 0 : bindless Texture2D table (t0, space0), the destination's raw view
//   set 1 : RWByteAddressBuffer      (u0, space1), the vertex buffer
//   push  : StreamResolvePush        (b0, space2), in target_readback_cs's layout
// Must match ConvertStreamResolveLocked in draw.cpp.

#include "deko3d.hlsli"
struct StreamResolvePush
{
    uint textureIndex;
    uint width;        // guest texels
    uint height;
    uint pitch;        // guest texels a row
    uint flags;        // 1 tiled, 2 red and blue exchanged in guest memory
    uint size;         // bytes of the buffer
    uint pad0;
    uint pad1;
};

#ifdef __spirv__
[[vk::push_constant]] ConstantBuffer<StreamResolvePush> g_Push;
#else
ConstantBuffer<StreamResolvePush> g_Push : register(b0, space2);
#endif

Texture2D<float4> g_Textures[] : register(t0, space0);
RWByteAddressBuffer g_Words : register(u0, space1);

uint TiledOffset(uint x, uint y, uint pitch)
{
    const uint shift = 2 + 6;
    const uint tile = ((x >> 5) + (y >> 5) * ((pitch + 31u) >> 5)) << shift;
    const uint micro = (((x & 7u) + ((y << 2) & 0x18u)) << shift) >> 6;
    const uint a = 2u * (tile + (micro & ~0xFu)) + (micro & 0xFu) + (((y >> 3) & 1u) << shift) + ((y & 1u) << 4);
    const uint b = ((2u * ((x >> 3) + ((y >> 2) & 2u))) & 6u) + ((y >> 4) & 1u);
    return ((b & 1u) << 11) + (((a >> 6) & 7u) << 8) + ((b & ~1u) << 5) + ((a & ~0x1FFu) << 3) + (a & 0x3Fu);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= g_Push.width || id.y >= g_Push.height)
        return;
    Texture2D<float4> source = g_Textures[NonUniformResourceIndex(g_Push.textureIndex)];
    uint textureWidth, textureHeight;
    source.GetDimensions(textureWidth, textureHeight);
    // The host texel at the guest texel's centre (the texel itself at a render scale of 1).
    const uint2 at = uint2(BANJO_UDIV((id.x * 2u + 1u) * textureWidth, g_Push.width * 2u),
                           BANJO_UDIV((id.y * 2u + 1u) * textureHeight, g_Push.height * 2u));
    uint4 c = uint4(saturate(source.Load(int3(at, 0))) * 255.0 + 0.5);
    if (g_Push.flags & 2u)
        c = c.zyxw;
    const uint offset = (g_Push.flags & 1u) ? TiledOffset(id.x, id.y, g_Push.pitch) : (id.y * g_Push.pitch + id.x) * 4u;
    if (offset + 4u <= g_Push.size)
        g_Words.Store(offset, c.x | (c.y << 8) | (c.z << 16) | (c.w << 24));
}
