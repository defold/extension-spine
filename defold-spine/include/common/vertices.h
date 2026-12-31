
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <common/geometry.h>
#include <common/region_quads.h>
#include <dmsdk/dlib/array.h>
#include <dmsdk/dlib/math.h>
#include <dmsdk/dlib/static_assert.h>
#include <dmsdk/dlib/vmath.h>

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

struct SpineIndexedDrawDesc
{
    uint32_t m_IndexStart;
    uint32_t m_IndexCount;
    uint32_t m_BlendMode; // spine::BlendMode
};

// Borrowed for one batch. Only a slot that needs more room asks the
// renderer for a size estimate. Returning zero selects geometric growth.
struct VertexReservation
{
    uint64_t (*m_Estimate)(void* user_data, uint32_t required);
    void* m_UserData;
};

// Zero means the requested data exceeds the 32-bit byte limit.
uint32_t GetVertexCapacity(uint32_t capacity, uint64_t required, VertexReservation* reservation);

// Both dmArray and graphics uploads use 32-bit byte sizes. Clamp spare
// capacity, but never allocate less than the number of elements to write.
template <typename T>
inline bool EnsureArrayFitsNumberGeometric(dmArray<T>& array, size_t num_to_add)
{
    if (array.Remaining() < num_to_add)
    {
        const uint64_t limit = UINT32_MAX / sizeof(T);
        if (num_to_add > limit - array.Size())
        {
            return false;
        }
        const uint64_t required = (uint64_t)array.Size() + num_to_add;
        const uint64_t grown = array.Capacity() ? (uint64_t)array.Capacity() * 2 : 16;
        array.SetCapacity((uint32_t)dmMath::Min(dmMath::Max(required, grown), limit));
        if (array.Capacity() < required)
        {
            return false;
        }
    }
    array.SetSize(array.Size() + (uint32_t)num_to_add);
    return true;
}

void GenerateVertexData(dmArray<GuiSpineVertex>& vertex_buffer, spine::Skeleton* skeleton, GeometryContext* context, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint);
void GenerateVertexData(dmArray<SpineVertex>& vertex_buffer, spine::Skeleton* skeleton, GeometryContext* context, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint);
bool GenerateIndexedVertexData(dmArray<SpineVertex>& vertex_buffer, dmArray<uint32_t>& index_buffer, spine::Skeleton* skeleton, GeometryContext* context,
                               const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint, dmArray<SpineIndexedDrawDesc>* draw_descs,
                               float* mesh_vertices, size_t mesh_float_count, VertexReservation* reservation, const RegionQuads* quads = 0);
void MergeIndexedDrawDescs(dmArray<SpineIndexedDrawDesc>& descs);

} // dmSpine
