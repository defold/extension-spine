#include <common/vertices.h>

namespace dmSpine
{
static inline dmVMath::Vector4 ToVector4(const spine::Color& color)
{
    return dmVMath::Vector4(color.r, color.g, color.b, color.a);
}

static inline void SetColors(SpineVertex& vertex, const dmVMath::Vector4& color, const spine::Color* dark_color)
{
    const PackedColor black = {0, 0, 0, 255};
    vertex.color     = PackColor(color.getX(), color.getY(), color.getZ(), color.getW());
    vertex.darkcolor = dark_color ? PackColor(dark_color->r, dark_color->g, dark_color->b, 1.0f) : black;
}

// The engine-owned GUI vertex format has float colors and no dark color
static inline void SetColors(GuiSpineVertex& vertex, const dmVMath::Vector4& color, const spine::Color*)
{
    vertex.r = color.getX();
    vertex.g = color.getY();
    vertex.b = color.getZ();
    vertex.a = color.getW();
}

static inline void SetUV(SpineVertex& vertex, const float* uv)
{
    vertex.u = PackUnorm16(uv[0]);
    vertex.v = PackUnorm16(uv[1]);
}

static inline void SetUV(GuiSpineVertex& vertex, const float* uv)
{
    vertex.u = uv[0];
    vertex.v = uv[1];
}

template <typename VertexType>
static inline void WriteVertex(VertexType& out, const VertexType& slot_vertex, const dmVMath::Matrix4& world, const float* position, const float* uv)
{
    // Spine positions are 2D, so the z column of the matrix isn't needed
    const dmVMath::Vector4 p = world.getCol0() * position[0] + world.getCol1() * position[1] + world.getCol3();
    out = slot_vertex;
    out.x = p.getX();
    out.y = p.getY();
    out.z = p.getZ();
    SetUV(out, uv);
}

template <typename Vertex, bool Indexed>
struct GeometryWriter
{
    dmArray<Vertex>&                m_Vertices;
    dmVMath::Matrix4                m_World; // Local copy so writing byte colors cannot alias the transform.
    const dmVMath::Vector4&         m_Tint;
    dmArray<uint32_t>*              m_Indices;
    dmArray<SpineIndexedDrawDesc>*  m_DrawDescs;
    uint32_t                        m_FirstDraw;
    VertexReservation*              m_Reservation;

    bool Write(const SlotGeometry& geometry, spine::Slot& slot, const spine::Color& skeleton_color, const spine::Color& attachment_color);
};

uint32_t GetVertexCapacity(uint32_t capacity, uint64_t required, VertexReservation* reservation)
{
    const uint64_t limit = UINT32_MAX / sizeof(SpineVertex);
    if (required > limit)
    {
        return 0;
    }

    // Double if the batch has no useful estimate. Cached copies have an
    // exact size. Keep some headroom for small pose and clipping changes.
    const uint64_t doubled = (uint64_t)capacity * 2;
    const uint64_t estimate = reservation ? reservation->m_Estimate(reservation->m_UserData, (uint32_t)required) : required;
    uint64_t target = dmMath::Max(required, doubled);
    if (estimate >= required && estimate <= limit)
    {
        target = dmMath::Max(estimate + estimate / 16, (uint64_t)capacity + capacity / 8);
        if (estimate <= doubled)
        {
            target = dmMath::Min(target, doubled);
        }
    }
    return (uint32_t)dmMath::Min(dmMath::Max(target, (uint64_t)16), limit);
}

static bool AppendDraw(dmArray<SpineIndexedDrawDesc>& draws, uint32_t first_draw, uint32_t start, uint32_t count, uint32_t blend)
{
    // Keep each model's ranges independent until the multi-pass cache has copied them.
    if (draws.Size() > first_draw && draws.Back().m_BlendMode == blend)
    {
        draws.Back().m_IndexCount += count;
        return true;
    }
    if (!EnsureArrayFitsNumberGeometric(draws, 1))
    {
        return false;
    }
    SpineIndexedDrawDesc& desc = draws.Back();
    desc.m_IndexStart = start;
    desc.m_IndexCount = count;
    desc.m_BlendMode = blend;
    return true;
}

template <typename Vertex, bool Indexed>
bool GeometryWriter<Vertex, Indexed>::Write(const SlotGeometry& geometry, spine::Slot& slot,
                                            const spine::Color& skeleton_color, const spine::Color& attachment_color)
{
    const size_t count = Indexed ? geometry.m_VertexCount : geometry.m_IndexCount;
    const uint32_t base = m_Vertices.Size();
    if (Indexed && m_Reservation)
    {
        if (m_Vertices.Remaining() < count)
        {
            const uint32_t capacity = GetVertexCapacity(m_Vertices.Capacity(), (uint64_t)base + count, m_Reservation);
            if (!capacity)
            {
                return false;
            }
            m_Vertices.SetCapacity(capacity);
            if (m_Vertices.Remaining() < count)
            {
                return false;
            }
        }
        m_Vertices.SetSize(base + count);
    }
    else if (!EnsureArrayFitsNumberGeometric(m_Vertices, count))
    {
        return false;
    }
    Vertex* dst = m_Vertices.Begin() + base;

    // All vertices of an attachment, including newly clipped ones, share its colors.
    Vertex vertex = {};
    spine::SlotPose& pose = slot.getAppliedPose();
    const spine::Color& color = pose.getColor();
    const dmVMath::Vector4 skeleton_tint = dmVMath::MulPerElem(ToVector4(skeleton_color), m_Tint);
    SetColors(vertex, dmVMath::MulPerElem(dmVMath::MulPerElem(skeleton_tint, ToVector4(color)), ToVector4(attachment_color)),
              pose.hasDarkColor() ? &pose.getDarkColor() : 0);

    for (uint32_t i = 0; i < count; ++i)
    {
        const uint32_t offset = (Indexed ? i : geometry.m_Indices[i]) * 2;
        WriteVertex(dst[i], vertex, m_World, geometry.m_Positions + offset, geometry.m_UVs + offset);
    }

    if (Indexed)
    {
        // Rebase directly into the 32-bit pass buffer. No intermediate 16-bit batch.
        const size_t index_count = geometry.m_IndexCount;
        const uint32_t start = m_Indices->Size();
        if (!EnsureArrayFitsNumberGeometric(*m_Indices, index_count))
        {
            return false;
        }
        uint32_t* indices = m_Indices->Begin() + start;
        for (uint32_t i = 0; i < index_count; ++i)
        {
            indices[i] = base + geometry.m_Indices[i];
        }

        if (m_DrawDescs)
        {
            return AppendDraw(*m_DrawDescs, m_FirstDraw, start, (uint32_t)index_count, (uint32_t)slot.getData().getBlendMode());
        }
    }
    return true;
}

template <typename Vertex, bool Indexed>
static bool GenerateGeometry(GeometryWriter<Vertex, Indexed>& writer, spine::Skeleton* skeleton, GeometryContext* context,
                             float* mesh_vertices, size_t mesh_float_count)
{
    if (!skeleton)
    {
        return true;
    }

    if (context)
    {
        return GenerateGeometry(writer, *skeleton, *context, mesh_vertices, mesh_float_count);
    }
    else
    {
        GeometryContext fallback;
        return GenerateGeometry(writer, *skeleton, fallback, mesh_vertices, mesh_float_count);
    }
}

void GenerateVertexData(dmArray<GuiSpineVertex>& vertex_buffer, spine::Skeleton* skeleton, GeometryContext* context, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint)
{
    GeometryWriter<GuiSpineVertex, false> writer = { vertex_buffer, world, color_tint, 0, 0, 0, 0 };
    uint32_t start = vertex_buffer.Size();
    if (!GenerateGeometry<GuiSpineVertex, false>(writer, skeleton, context, 0, 0))
    {
        vertex_buffer.SetSize(start);
    }
}

void GenerateVertexData(dmArray<SpineVertex>& vertex_buffer, spine::Skeleton* skeleton, GeometryContext* context, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint)
{
    GeometryWriter<SpineVertex, false> writer = { vertex_buffer, world, color_tint, 0, 0, 0, 0 };
    uint32_t start = vertex_buffer.Size();
    if (!GenerateGeometry<SpineVertex, false>(writer, skeleton, context, 0, 0))
    {
        vertex_buffer.SetSize(start);
    }
}

bool GenerateIndexedVertexData(dmArray<SpineVertex>& vertex_buffer, dmArray<uint32_t>& index_buffer, spine::Skeleton* skeleton, GeometryContext* context,
                               const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint, dmArray<SpineIndexedDrawDesc>* draw_descs_out,
                               float* mesh_vertices, size_t mesh_float_count, VertexReservation* reservation)
{
    GeometryWriter<SpineVertex, true> writer = { vertex_buffer, world, color_tint, &index_buffer, draw_descs_out, draw_descs_out ? draw_descs_out->Size() : 0, reservation };
    return GenerateGeometry(writer, skeleton, context, mesh_vertices, mesh_float_count);
}

void MergeIndexedDrawDescs(dmArray<SpineIndexedDrawDesc>& descs)
{
    if (descs.Size() < 2)
        return;

    // Commands cover consecutive index ranges. The write position never
    // passes the read position, so compact equal blend modes in place.
    uint32_t current = 0;
    for (uint32_t i = 1; i < descs.Size(); ++i)
    {
        if (descs[current].m_BlendMode == descs[i].m_BlendMode)
        {
            descs[current].m_IndexCount += descs[i].m_IndexCount;
        }
        else
        {
            ++current;
            if (current != i)
                descs[current] = descs[i];
        }
    }
    descs.SetSize(current + 1);
}

} // namespace dmSpine
