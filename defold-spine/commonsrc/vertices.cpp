#include <common/vertices.h>

namespace dmSpine
{
void AddRegionQuad(RegionQuads& quads, spine::Attachment* attachment)
{
    if (!attachment || GetGeometryType(attachment->getRTTI()) != GEOMETRY_REGION)
        return;

    spine::Sequence& sequence = static_cast<spine::RegionAttachment*>(attachment)->getSequence();
    if (sequence.getRegions().size() != 1)
        return;

    // Offsets start at the bottom left. Spine emits vertices starting at
    // the bottom right and stores the UVs in that output order already.
    RegionQuad quad;
    const float* offsets = sequence.getOffsets(0).buffer();
    const float* uvs = sequence.getUVs(0).buffer();
    for (uint32_t i = 0; i < 4; ++i)
    {
        const uint32_t corner = (i + 3) % 4;
        quad.m_X[i] = offsets[2 * corner];
        quad.m_Y[i] = offsets[2 * corner + 1];
        quad.m_UV[2 * i] = PackUnorm16(uvs[2 * i]);
        quad.m_UV[2 * i + 1] = PackUnorm16(uvs[2 * i + 1]);
    }

    if (quads.Full())
    {
        // Use an odd bucket count for aligned pointer keys.
        const uint32_t capacity = quads.Capacity() ? quads.Capacity() * 2 : 8;
        quads.SetCapacity(capacity + 1, capacity);
        if (quads.Full())
            return;
    }
    quads.Put((uintptr_t)attachment, quad);
}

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
    dmVMath::Vector4                m_Tint;
    dmArray<uint32_t>*              m_Indices;
    dmArray<SpineIndexedDrawDesc>*  m_DrawDescs;
    uint32_t                        m_FirstDraw;
    VertexReservation*              m_Reservation;
    const RegionQuads*              m_Quads;

    bool ReserveVertices(size_t count);
    bool Write(const SlotGeometry& geometry, spine::Slot& slot, const spine::Color& attachment_color);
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
bool GeometryWriter<Vertex, Indexed>::ReserveVertices(size_t count)
{
    if (!Indexed || !m_Reservation)
        return EnsureArrayFitsNumberGeometric(m_Vertices, count);

    const uint32_t base = m_Vertices.Size();
    if (m_Vertices.Remaining() < count)
    {
        const uint32_t capacity = GetVertexCapacity(m_Vertices.Capacity(), (uint64_t)base + count, m_Reservation);
        if (!capacity)
            return false;
        m_Vertices.SetCapacity(capacity);
        if (m_Vertices.Remaining() < count)
            return false;
    }
    m_Vertices.SetSize(base + count);
    return true;
}

template <typename Vertex>
static inline void SetSlotColors(Vertex& vertex, spine::SlotPose& pose, const dmVMath::Vector4& tint, const spine::Color& attachment_color)
{
    SetColors(vertex, dmVMath::MulPerElem(dmVMath::MulPerElem(tint, ToVector4(pose.getColor())), ToVector4(attachment_color)),
              pose.hasDarkColor() ? &pose.getDarkColor() : 0);
}

template <typename Vertex, bool Indexed>
bool GeometryWriter<Vertex, Indexed>::Write(const SlotGeometry& geometry, spine::Slot& slot, const spine::Color& attachment_color)
{
    const size_t count = Indexed ? geometry.m_VertexCount : geometry.m_IndexCount;
    const uint32_t base = m_Vertices.Size();
    if (!ReserveVertices(count))
        return false;
    Vertex* dst = m_Vertices.Begin() + base;

    // All vertices of an attachment, including newly clipped ones, share its colors.
    Vertex vertex = {};
    SetSlotColors(vertex, slot.getAppliedPose(), m_Tint, attachment_color);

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

// Match the separate vector multiplies and adds in WriteVertex.
static inline dsimd_float4_t TransformWorldAxis(dsimd_float4_t x, dsimd_float4_t y, float a, float b, float translation)
{
    return SimdAdd(SimdAdd(SimdMul(x, SimdSplat(a)), SimdMul(y, SimdSplat(b))), SimdSplat(translation));
}

template <>
inline bool WriteRegionRun(GeometryWriter<SpineVertex, true>& writer, spine::Slot** slots, size_t remaining,
                           GeometryContext& context, size_t& count)
{
    if (!writer.m_Quads)
        return true;

    // Walk the applied order, stopping before a mask, unprepared attachment
    // or blend change. Leave that slot for the regular geometry loop.
    const uint32_t blend = writer.m_DrawDescs ? (uint32_t)slots[0]->getData().getBlendMode() : 0;
    spine::Array<const RegionQuad*>& run = context.m_QuadRun;
    run.clear();
    for (size_t i = 0; i < remaining; ++i)
    {
        spine::Slot& slot = *slots[i];
        spine::SlotPose& pose = slot.getAppliedPose();
        spine::Attachment* attachment = pose.getAttachment();
        const RegionQuad* quad = writer.m_Quads->Get((uintptr_t)attachment);
        if (!quad || !slot.getBone().isActive() || pose.getColor().a == 0 ||
            static_cast<spine::RegionAttachment*>(attachment)->getColor().a == 0 ||
            (writer.m_DrawDescs && (uint32_t)slot.getData().getBlendMode() != blend))
            break;
        run.add(quad);
    }
    count = run.size();
    if (!count)
        return true;

    const uint32_t base = writer.m_Vertices.Size();
    const uint32_t start = writer.m_Indices->Size();
    if (count > UINT32_MAX / (4 * sizeof(SpineVertex)) || !writer.ReserveVertices(4 * count) ||
        !EnsureArrayFitsNumberGeometric(*writer.m_Indices, 6 * count))
        return false;

    const dmVMath::Matrix4& world = writer.m_World;
    SpineVertex* dst = writer.m_Vertices.Begin() + base;
    uint32_t* indices = writer.m_Indices->Begin() + start;
    for (uint32_t i = 0; i < count; ++i, dst += 4, indices += 6)
    {
        const RegionQuad& quad = *run[i];
        spine::Slot& slot = *slots[i];
        spine::SlotPose& pose = slot.getAppliedPose();
        spine::BonePose& bone = slot.getBone().getAppliedPose();
        const dsimd_float4_t x = SimdLoad(quad.m_X), y = SimdLoad(quad.m_Y);
        const dsimd_float4_t bx = TransformBoneAxis(x, y, bone.getA(), bone.getB(), bone.getWorldX());
        const dsimd_float4_t by = TransformBoneAxis(x, y, bone.getC(), bone.getD(), bone.getWorldY());
        const dsimd_float4_t wx = TransformWorldAxis(bx, by, world.getCol0().getX(), world.getCol1().getX(), world.getCol3().getX());
        const dsimd_float4_t wy = TransformWorldAxis(bx, by, world.getCol0().getY(), world.getCol1().getY(), world.getCol3().getY());
        const dsimd_float4_t wz = TransformWorldAxis(bx, by, world.getCol0().getZ(), world.getCol1().getZ(), world.getCol3().getZ());

        SpineVertex vertex = {};
        SetSlotColors(vertex, pose, writer.m_Tint, static_cast<spine::RegionAttachment*>(pose.getAttachment())->getColor());
        for (int j = 0; j < 4; ++j)
        {
            vertex.x = SimdLane(wx, j);
            vertex.y = SimdLane(wy, j);
            vertex.z = SimdLane(wz, j);
            vertex.u = quad.m_UV[2 * j];
            vertex.v = quad.m_UV[2 * j + 1];
            dst[j] = vertex;
        }
        const uint32_t first = base + 4 * i;
        indices[0] = indices[5] = first;
        indices[1] = first + 1;
        indices[2] = indices[3] = first + 2;
        indices[4] = first + 3;
    }
    SimdFinish();
    return !writer.m_DrawDescs || AppendDraw(*writer.m_DrawDescs, writer.m_FirstDraw, start, (uint32_t)count * 6, blend);
}

template <typename Vertex, bool Indexed>
static bool GenerateGeometry(GeometryWriter<Vertex, Indexed>& writer, spine::Skeleton* skeleton, GeometryContext* context,
                             float* mesh_vertices, size_t mesh_float_count)
{
    if (!skeleton)
    {
        return true;
    }

    writer.m_Tint = dmVMath::MulPerElem(ToVector4(skeleton->getColor()), writer.m_Tint);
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
    GeometryWriter<GuiSpineVertex, false> writer = { vertex_buffer, world, color_tint, 0, 0, 0, 0, 0 };
    uint32_t start = vertex_buffer.Size();
    if (!GenerateGeometry<GuiSpineVertex, false>(writer, skeleton, context, 0, 0))
    {
        vertex_buffer.SetSize(start);
    }
}

void GenerateVertexData(dmArray<SpineVertex>& vertex_buffer, spine::Skeleton* skeleton, GeometryContext* context, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint)
{
    GeometryWriter<SpineVertex, false> writer = { vertex_buffer, world, color_tint, 0, 0, 0, 0, 0 };
    uint32_t start = vertex_buffer.Size();
    if (!GenerateGeometry<SpineVertex, false>(writer, skeleton, context, 0, 0))
    {
        vertex_buffer.SetSize(start);
    }
}

bool GenerateIndexedVertexData(dmArray<SpineVertex>& vertex_buffer, dmArray<uint32_t>& index_buffer, spine::Skeleton* skeleton, GeometryContext* context,
                               const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint, dmArray<SpineIndexedDrawDesc>* draw_descs_out,
                               float* mesh_vertices, size_t mesh_float_count, VertexReservation* reservation, const RegionQuads* quads)
{
    GeometryWriter<SpineVertex, true> writer = { vertex_buffer, world, color_tint, &index_buffer, draw_descs_out, draw_descs_out ? draw_descs_out->Size() : 0, reservation, quads };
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
