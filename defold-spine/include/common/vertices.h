
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <dmsdk/dlib/array.h>
#include <dmsdk/dlib/math.h>
#include <dmsdk/dlib/static_assert.h>
#include <dmsdk/dlib/vmath.h>

struct spSkeleton;
struct spSkeletonClipping;

namespace dmSpine
{

// Must match the engine-owned GUI BoxVertex layout.
struct GuiSpineVertex
{
    float x, y, z;
    float u, v;
    float r, g, b, a;
    float page_index;
};

// RGBA8 color, read as a normalized attribute
struct PackedColor
{
    uint8_t r, g, b, a;
};

// Must match the vertex declarations in comp_spine_model.cpp and spineext.clj, and Spine.SpineVertex in Spine.java.
// Every attribute is a multiple of 4 bytes, as WebGPU has no smaller formats and backends pad the stride to 4 bytes.
struct SpineVertex
{
    float       x, y, z;
    uint16_t    u, v;       // Normalized. Atlas UVs are always within [0, 1].
    PackedColor color;      // Normalized, not premultiplied
    PackedColor darkcolor;  // Normalized, not premultiplied. Alpha is unused and always 255.
    float       page_index;
};

DM_STATIC_ASSERT(sizeof(SpineVertex) == 28, Invalid_Struct_Size);
DM_STATIC_ASSERT(offsetof(SpineVertex, u) == 12, Invalid_Struct_Offset);
DM_STATIC_ASSERT(offsetof(SpineVertex, color) == 16, Invalid_Struct_Offset);
DM_STATIC_ASSERT(offsetof(SpineVertex, darkcolor) == 20, Invalid_Struct_Offset);
DM_STATIC_ASSERT(offsetof(SpineVertex, page_index) == 24, Invalid_Struct_Offset);

// Clamps to [0, 1] and scales to [0, max], rounding to nearest. NaN becomes 0, which depends on the argument order.
inline int32_t PackUnorm(float value, float max)
{
    return (int32_t)(dmMath::Min(dmMath::Max(value, 0.0f), 1.0f) * max + 0.5f);
}

inline uint16_t PackUnorm16(float value)
{
    return (uint16_t)PackUnorm(value, 65535.0f);
}

inline PackedColor PackColor(float r, float g, float b, float a)
{
    PackedColor color = {(uint8_t)PackUnorm(r, 255.0f), (uint8_t)PackUnorm(g, 255.0f), (uint8_t)PackUnorm(b, 255.0f), (uint8_t)PackUnorm(a, 255.0f)};
    return color;
}

struct SpineModelBounds
{
    float minX;
    float minY;
    float maxX;
    float maxY;
};

struct SpineDrawDesc
{
    uint32_t m_VertexStart;
    uint32_t m_VertexCount;
    uint32_t m_BlendMode; // spBlendMode
};

struct SpineIndexedDrawDesc
{
    uint32_t m_IndexStart;
    uint32_t m_IndexCount;
    uint32_t m_BlendMode; // spBlendMode
};

// Grows the array by num_to_add elements, doubling the capacity when it runs out. Returns the previous size.
template <typename T>
inline uint32_t EnsureArrayFitsNumberGeometric(dmArray<T>& array, uint32_t num_to_add)
{
    if (array.Remaining() < num_to_add)
    {
        uint32_t required_capacity = array.Size() + num_to_add;
        uint32_t grown_capacity = array.Capacity() ? array.Capacity() * 2 : 16;
        array.SetCapacity(dmMath::Max(required_capacity, grown_capacity));
    }
    uint32_t prev_size = array.Size();
    array.SetSize(prev_size + num_to_add);
    return prev_size;
}

uint32_t CalcVertexBufferSize(const spSkeleton* skeleton, spSkeletonClipping* skeleton_clipper, uint32_t* out_max_triangle_count);
uint32_t CalcDrawDescCount(const spSkeleton* skeleton);
uint32_t GenerateVertexData(dmArray<GuiSpineVertex>& vertex_buffer, const spSkeleton* skeleton, spSkeletonClipping* skeleton_clipper, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint, dmArray<SpineDrawDesc>* draw_descs);
uint32_t GenerateVertexData(dmArray<SpineVertex>& vertex_buffer, const spSkeleton* skeleton, spSkeletonClipping* skeleton_clipper, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint, dmArray<SpineDrawDesc>* draw_descs);
uint32_t GenerateIndexedVertexData(dmArray<SpineVertex>& vertex_buffer, dmArray<uint32_t>& index_buffer, const spSkeleton* skeleton, spSkeletonClipping* skeleton_clipper, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint, dmArray<SpineIndexedDrawDesc>* draw_descs, dmArray<float>& scratch);
void GetSkeletonBounds(const spSkeleton* skeleton, SpineModelBounds& bounds, dmArray<float>& scratch);
void MergeDrawDescs(const dmArray<SpineDrawDesc>& src, dmArray<SpineDrawDesc>& dst);
void MergeIndexedDrawDescs(const dmArray<SpineIndexedDrawDesc>& src, dmArray<SpineIndexedDrawDesc>& dst);

} // dmSpine
