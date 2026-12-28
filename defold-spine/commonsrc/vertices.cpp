#include <common/vertices.h>
namespace dmSpine
{
static const float COLOR_BYTE_TO_FLOAT = 1.0f / 255.0f;

// Match the color quantization of Spine's render commands before applying Defold tint.
static inline float ColorChannel(float value)
{
    return (uint8_t)(value * 255.0f) * COLOR_BYTE_TO_FLOAT;
}

static inline void SetDarkColor(SpineVertex& vertex, spine::SlotPose& pose)
{
    if (pose.hasDarkColor())
    {
        const spine::Color& color = pose.getDarkColor();
        vertex.dark_r = ColorChannel(color.r);
        vertex.dark_g = ColorChannel(color.g);
        vertex.dark_b = ColorChannel(color.b);
    }
}

static inline void SetDarkColor(GuiSpineVertex&, spine::SlotPose&) {}

template <typename Vertex, bool Indexed>
struct GeometryWriter
{
    dmArray<Vertex>&                m_Vertices;
    const dmVMath::Matrix4&         m_World;
    const dmVMath::Vector4&         m_Tint;
    dmArray<uint32_t>*              m_Indices;
    dmArray<SpineIndexedDrawDesc>*  m_DrawDescs;
    uint32_t                        m_FirstDraw;

    void Write(const SlotGeometry& geometry, spine::Slot& slot, const spine::Color& skeleton_color, const spine::Color& attachment_color);
};

static void AppendDraw(dmArray<SpineIndexedDrawDesc>& draws, uint32_t first_draw, uint32_t start, uint32_t count, uint32_t blend)
{
    // Keep each model's ranges independent until the multi-pass cache has copied them.
    if (draws.Size() > first_draw && draws.Back().m_BlendMode == blend)
    {
        draws.Back().m_IndexCount += count;
        return;
    }
    uint32_t index = EnsureArrayFitsNumberGeometric(draws, 1);
    SpineIndexedDrawDesc& desc = draws[index];
    desc.m_IndexStart = start;
    desc.m_IndexCount = count;
    desc.m_BlendMode = blend;
}

template <typename Vertex, bool Indexed>
void GeometryWriter<Vertex, Indexed>::Write(const SlotGeometry& geometry, spine::Slot& slot,
                                            const spine::Color& skeleton_color, const spine::Color& attachment_color)
{
    const uint32_t count = Indexed ? geometry.m_VertexCount : geometry.m_IndexCount;
    const uint32_t base = EnsureArrayFitsNumberGeometric(m_Vertices, count);
    Vertex* dst = m_Vertices.Begin() + base;

    // All vertices of an attachment, including newly clipped ones, share its colors.
    Vertex vertex = {};
    spine::SlotPose& pose = slot.getAppliedPose();
    const spine::Color& color = pose.getColor();
    vertex.r = ColorChannel(skeleton_color.r * color.r * attachment_color.r) * m_Tint.getX();
    vertex.g = ColorChannel(skeleton_color.g * color.g * attachment_color.g) * m_Tint.getY();
    vertex.b = ColorChannel(skeleton_color.b * color.b * attachment_color.b) * m_Tint.getZ();
    vertex.a = ColorChannel(skeleton_color.a * color.a * attachment_color.a) * m_Tint.getW();
    SetDarkColor(vertex, pose);

    for (uint32_t i = 0; i < count; ++i)
    {
        const uint32_t offset = (Indexed ? i : geometry.m_Indices[i]) * 2;
        const dmVMath::Vector4 position = m_World * dmVMath::Point3(geometry.m_Positions[offset], geometry.m_Positions[offset + 1], 0.0f);
        vertex.x = position.getX();
        vertex.y = position.getY();
        vertex.z = position.getZ();
        vertex.u = geometry.m_UVs[offset];
        vertex.v = geometry.m_UVs[offset + 1];
        dst[i] = vertex;
    }

    if (Indexed)
    {
        // Rebase directly into the 32-bit pass buffer. No intermediate 16-bit batch.
        const uint32_t index_count = geometry.m_IndexCount;
        const uint32_t start = EnsureArrayFitsNumberGeometric(*m_Indices, index_count);
        uint32_t* indices = m_Indices->Begin() + start;
        for (uint32_t i = 0; i < index_count; ++i)
        {
            indices[i] = base + geometry.m_Indices[i];
        }

        if (m_DrawDescs)
        {
            AppendDraw(*m_DrawDescs, m_FirstDraw, start, index_count, (uint32_t)slot.getData().getBlendMode());
        }
    }
}

template <typename Vertex, bool Indexed>
static void GenerateGeometry(GeometryWriter<Vertex, Indexed>& writer, spine::Skeleton* skeleton, GeometryContext* context,
                             float* mesh_vertices, size_t mesh_float_count)
{
    if (!skeleton)
    {
        return;
    }

    if (context)
    {
        GenerateGeometry(writer, *skeleton, *context, mesh_vertices, mesh_float_count);
    }
    else
    {
        GeometryContext fallback;
        GenerateGeometry(writer, *skeleton, fallback, mesh_vertices, mesh_float_count);
    }
}

void GenerateVertexData(dmArray<GuiSpineVertex>& vertex_buffer, spine::Skeleton* skeleton, GeometryContext* context, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint)
{
    GeometryWriter<GuiSpineVertex, false> writer = { vertex_buffer, world, color_tint, 0, 0, 0 };
    GenerateGeometry<GuiSpineVertex, false>(writer, skeleton, context, 0, 0);
}

void GenerateVertexData(dmArray<SpineVertex>& vertex_buffer, spine::Skeleton* skeleton, GeometryContext* context, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint)
{
    GeometryWriter<SpineVertex, false> writer = { vertex_buffer, world, color_tint, 0, 0, 0 };
    GenerateGeometry<SpineVertex, false>(writer, skeleton, context, 0, 0);
}

void GenerateIndexedVertexData(dmArray<SpineVertex>& vertex_buffer, dmArray<uint32_t>& index_buffer, spine::Skeleton* skeleton, GeometryContext* context,
                               const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint, dmArray<SpineIndexedDrawDesc>* draw_descs_out,
                               float* mesh_vertices, size_t mesh_float_count)
{
    GeometryWriter<SpineVertex, true> writer = { vertex_buffer, world, color_tint, &index_buffer, draw_descs_out, draw_descs_out ? draw_descs_out->Size() : 0 };
    GenerateGeometry<SpineVertex, true>(writer, skeleton, context, mesh_vertices, mesh_float_count);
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
