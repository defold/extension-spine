#include <common/vertices.h>

#include <spine/extension.h>
#include <spine/Skeleton.h>
#include <spine/SkeletonClipping.h>
#include <spine/Slot.h>
#include <spine/Attachment.h>
#include <spine/MeshAttachment.h>
#include <spine/RegionAttachment.h>

#include <float.h>                      // using FLT_MAX
#include <dmsdk/dlib/math.h>

namespace dmSpine
{
    static const uint32_t ATTACHMENT_REGION_VERTEX_COUNT = 4; // Region attachments render as quads.
    static const uint16_t QUAD_INDICES[]                 = {0, 1, 2, 2, 3, 0};
    static const uint32_t ATTACHMENT_REGION_INDEX_COUNT  = sizeof(QUAD_INDICES) / sizeof(QUAD_INDICES[0]);
    static const uint32_t ATTACHMENT_REGION_NUM_FLOATS   = ATTACHMENT_REGION_VERTEX_COUNT * 2;
    static const float COLOR_ALPHA_EPSILON               = 1e-6f;

    static inline bool HasRenderableAlpha(float alpha)
    {
        // Spine color channels are floats, so treat near-zero alpha as invisible.
        return alpha > COLOR_ALPHA_EPSILON;
    }

    static inline bool SkipInvisibleClippedAttachment(spSkeletonClipping* skeleton_clipper, spSlot* slot, float alpha)
    {
        if (HasRenderableAlpha(alpha))
        {
            return false;
        }

        // Invisible attachments still need to advance the clipper state for the slot.
        spSkeletonClipping_clipEnd(skeleton_clipper, slot);
        return true;
    }

static inline dmVMath::Vector4 ToVector4(const spColor& color)
{
    return dmVMath::Vector4(color.r, color.g, color.b, color.a);
}

static inline void SetColors(SpineVertex& vertex, const dmVMath::Vector4& color, const spColor* dark_color)
{
    const PackedColor black = {0, 0, 0, 255};
    vertex.color     = PackColor(color.getX(), color.getY(), color.getZ(), color.getW());
    vertex.darkcolor = dark_color ? PackColor(dark_color->r, dark_color->g, dark_color->b, 1.0f) : black;
}

// The engine-owned GUI vertex format has float colors and no dark color
static inline void SetColors(GuiSpineVertex& vertex, const dmVMath::Vector4& color, const spColor*)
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

// Creates a vertex with everything that is the same for all vertices of a slot. The tint only applies to the light color.
template <typename VertexType>
static inline VertexType CreateSlotVertex(const spSlot* slot, const spColor* attachment_color, const dmVMath::Vector4& skeleton_tint)
{
    VertexType vertex = {};
    SetColors(vertex, dmVMath::MulPerElem(dmVMath::MulPerElem(skeleton_tint, ToVector4(slot->color)), ToVector4(*attachment_color)), slot->darkColor);
    return vertex;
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

template <typename T>
static uint32_t EnsureArrayFitsNumber(dmArray<T>& array, uint32_t num_to_add)
{
    if (array.Remaining() < num_to_add)
    {
        array.OffsetCapacity(num_to_add - array.Remaining());
    }
    uint32_t prev_size = array.Size();
    array.SetSize(prev_size+num_to_add);
    return prev_size;
}

template <typename T>
static void EnsureArraySize(dmArray<T>& array, uint32_t size)
{
    if (array.Capacity() < size)
    {
        array.SetCapacity(size);
    }
    array.SetSize(size);
}

void GetSkeletonBounds(const spSkeleton* skeleton, SpineModelBounds& bounds, dmArray<float>& scratch)
{
    // Clipping attachments are intentionally ignored here. The unclipped region/mesh
    // bounds conservatively contain the clipped output and are cheaper to compute.
    // Invisible attachments are included because the editor uses this function as a
    // fallback when the first frame does not generate any render vertices.
    EnsureArraySize(scratch, ATTACHMENT_REGION_NUM_FLOATS);

    // a "negative" bounding rectangle for starters
    bounds.minX = FLT_MAX;
    bounds.minY = FLT_MAX;
    bounds.maxX = -FLT_MAX;
    bounds.maxY = -FLT_MAX;

    // For each slot in the draw order array of the skeleton
    for (int s = 0; s < skeleton->slotsCount; ++s)
    {
        spSlot* slot = skeleton->drawOrder[s];

        // Fetch the currently active attachment, continue
        // with the next slot in the draw order if no
        // attachment is active on the slot
        spAttachment* attachment = slot->attachment;
        if (!attachment)
        {
            continue;
        }

        int num_world_vertices = 0;
        spAttachmentType type = attachment->type;

        // Fill the vertices array depending on the type of attachment
        if (type == SP_ATTACHMENT_REGION)
        {
            // Cast to an spRegionAttachment so we can get the rendererObject
            // and compute the world vertices
            spRegionAttachment* regionAttachment = (spRegionAttachment*)attachment;
            // Computed the world vertices positions for the 4 vertices that make up
            // the rectangular region attachment. This assumes the world transform of the
            // bone to which the slot (and hence attachment) is attached has been calculated
            // before rendering via spSkeleton_updateWorldTransform
            spRegionAttachment_computeWorldVertices(regionAttachment, slot, scratch.Begin(), 0, 2);
            num_world_vertices = 4;
        }
        else if (type == SP_ATTACHMENT_MESH)
        {
            // Cast to an spMeshAttachment so we can get the rendererObject
            // and compute the world vertices
            spMeshAttachment* mesh = (spMeshAttachment*)attachment;
            num_world_vertices = mesh->super.worldVerticesLength / 2;

            EnsureArraySize(scratch, num_world_vertices*2);

            // Computed the world vertices positions for the vertices that make up
            // the mesh attachment. This assumes the world transform of the
            // bone to which the slot (and hence attachment) is attached has been calculated
            // before rendering via spSkeleton_updateWorldTransform

            spVertexAttachment_computeWorldVertices(SUPER(mesh), slot, 0, num_world_vertices*2, scratch.Begin(), 0, 2);
        }

        if (type == SP_ATTACHMENT_REGION || type == SP_ATTACHMENT_MESH) {
            // go through vertex coords and update max/min for X and Y
            float* coords = scratch.Begin();
            for (int i=0; i<num_world_vertices; i++) {
                float x = *coords++;
                float y = *coords++;
                bounds.minX = dmMath::Min(x, bounds.minX);
                bounds.minY = dmMath::Min(y, bounds.minY);
                bounds.maxX = dmMath::Max(x, bounds.maxX);
                bounds.maxY = dmMath::Max(y, bounds.maxY);
            }
        }
    }
}

static void CalcAndAddVertexBufferAttachment(spAttachment* attachment, uint32_t* out_indices, uint32_t* out_vertices)
{
    spAttachmentType type = attachment->type;
    if (type == SP_ATTACHMENT_REGION)
    {
        spRegionAttachment* regionAttachment = (spRegionAttachment*)attachment;
        if (!HasRenderableAlpha(regionAttachment->color.a))
        {
            return;
        }
        *out_indices += ATTACHMENT_REGION_INDEX_COUNT;
    }
    else if (type == SP_ATTACHMENT_MESH)
    {
        spMeshAttachment* mesh     = (spMeshAttachment*)attachment;
        if (!HasRenderableAlpha(mesh->color.a))
        {
            return;
        }
        uint32_t num_tri_vertices  = SUPER(mesh)->worldVerticesLength;
        *out_indices                += (uint32_t)mesh->trianglesCount; // It's a list of indices, where each 3-tuple define a triangle

        if (num_tri_vertices > *out_vertices)
        {
            *out_vertices = num_tri_vertices;
        }
    }
}

static void CalcAndAddVertexBufferAttachmentByClipper(dmArray<float>& scratch, spSlot* slot, spAttachment* attachment, spSkeletonClipping* skeleton_clipper, uint32_t* out_indices, uint32_t* out_vertices)
{
    float page_index        = 0;
    uint16_t* indices       = 0;
    uint32_t vertex_count   = 0;
    uint32_t indices_count  = 0;
    float* uvs              = 0;
    float* vertices         = 0;
    spAttachmentType type = attachment->type;
    if (type == SP_ATTACHMENT_REGION)
    {
        EnsureArraySize(scratch, ATTACHMENT_REGION_NUM_FLOATS);
        spRegionAttachment* regionAttachment = (spRegionAttachment*)attachment;
        if (SkipInvisibleClippedAttachment(skeleton_clipper, slot, regionAttachment->color.a))
        {
            return;
        }
        spRegionAttachment_computeWorldVertices(regionAttachment, slot, scratch.Begin(), 0, 2);

        vertex_count  = ATTACHMENT_REGION_VERTEX_COUNT;
        uvs           = regionAttachment->uvs;
        indices       = (uint16_t*) QUAD_INDICES;
        indices_count = ATTACHMENT_REGION_INDEX_COUNT;
        vertices      = scratch.Begin();
    }
    else if (type == SP_ATTACHMENT_MESH)
    {
        spMeshAttachment *mesh = (spMeshAttachment *) attachment;
        if (SkipInvisibleClippedAttachment(skeleton_clipper, slot, mesh->color.a))
        {
            return;
        }
        EnsureArraySize(scratch, mesh->super.worldVerticesLength);
        spVertexAttachment_computeWorldVertices(SUPER(mesh), slot, 0, mesh->super.worldVerticesLength, scratch.Begin(), 0, 2);

        vertex_count  = mesh->super.worldVerticesLength;
        uvs           = mesh->uvs;
        indices       = mesh->triangles;
        indices_count = mesh->trianglesCount;
        vertices      = scratch.Begin();
    }

    spSkeletonClipping_clipTriangles(skeleton_clipper, vertices, vertex_count, indices, indices_count, uvs, 2);
    indices_count = skeleton_clipper->clippedTriangles->size;

    *out_indices             += indices_count;
    *out_vertices = dmMath::Max(*out_vertices, vertex_count);
}

uint32_t CalcVertexBufferSize(const spSkeleton* skeleton, spSkeletonClipping* skeleton_clipper, uint32_t* out_vertices)
{
    // This scratch buffer is used to calculate number of verties if the skeleton has a clipper attachment
    // We don't know the number of vertices and indices unless we do the actual clipping, so we need somewhere
    // to store the intermediate position floats until clipping is done.
    dmArray<float> scratch_attachment;
    uint32_t vertex_count       = 0;
    uint32_t max_triangle_count = 8;

    for (int s = 0; s < skeleton->slotsCount; ++s)
    {
        spSlot* slot = skeleton->drawOrder[s];
        spAttachment* attachment = slot->attachment;
        if (!attachment)
        {
            spSkeletonClipping_clipEnd(skeleton_clipper, slot);
            continue;
        }

        if (!HasRenderableAlpha(slot->color.a) || !slot->bone->active)
        {
            spSkeletonClipping_clipEnd(skeleton_clipper, slot);
            continue;
        }
        spAttachmentType type = attachment->type;

        if (type == SP_ATTACHMENT_CLIPPING)
        {
            spClippingAttachment* clip = (spClippingAttachment*) attachment;
            spSkeletonClipping_clipStart(skeleton_clipper, slot, clip);
            continue;
        }
        if (type == SP_ATTACHMENT_REGION || type == SP_ATTACHMENT_MESH)
        {
            if (spSkeletonClipping_isClipping(skeleton_clipper))
            {
                CalcAndAddVertexBufferAttachmentByClipper(scratch_attachment, slot, attachment, skeleton_clipper, &vertex_count, &max_triangle_count);
            }
            else
            {
                CalcAndAddVertexBufferAttachment(attachment, &vertex_count, &max_triangle_count);
            }
        }
        else
        {
            continue;
        }
        spSkeletonClipping_clipEnd(skeleton_clipper, slot);
    }
    spSkeletonClipping_clipEnd2(skeleton_clipper);
    if (out_vertices)
    {
        *out_vertices = max_triangle_count;
    }
    return vertex_count;
}

uint32_t CalcDrawDescCount(const spSkeleton* skeleton)
{
    uint32_t count = 0;
    for (int s = 0; s < skeleton->slotsCount; ++s)
    {
        spSlot* slot = skeleton->drawOrder[s];
        spAttachment* attachment = slot->attachment;
        if (!attachment)
        {
            continue;
        }

        spAttachmentType type = attachment->type;
        if (type == SP_ATTACHMENT_REGION || type == SP_ATTACHMENT_MESH)
        {
            count++;
        }
    }
    return count;
}

template <typename VertexType>
static uint32_t GenerateVertexDataInternal(dmArray<VertexType>& vertex_buffer, const spSkeleton* skeleton, spSkeletonClipping* skeleton_clipper, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint, dmArray<SpineDrawDesc>* draw_descs_out)
{
    dmArray<float> scratch_vertex_floats;
    int vindex                  = vertex_buffer.Size();
    int vindex_start            = vindex;
    uint32_t max_triangle_count = 0;
    uint32_t estimated_vcount   = CalcVertexBufferSize(skeleton, skeleton_clipper, &max_triangle_count);
    const dmVMath::Vector4 skeleton_tint = dmVMath::MulPerElem(ToVector4(skeleton->color), color_tint);

    EnsureArrayFitsNumber(scratch_vertex_floats, max_triangle_count);
    EnsureArrayFitsNumber(vertex_buffer, estimated_vcount);

    // For each slot in the draw order array of the skeleton
    for (int s = 0; s < skeleton->slotsCount; ++s)
    {
        spSlot* slot = skeleton->drawOrder[s];

        // Fetch the currently active attachment, continue
        // with the next slot in the draw order if no
        // attachment is active on the slot
        spAttachment* attachment = slot->attachment;
        if (!attachment)
        {
            spSkeletonClipping_clipEnd(skeleton_clipper, slot);
            continue;
        }

        if (!HasRenderableAlpha(slot->color.a) || !slot->bone->active)
        {
            spSkeletonClipping_clipEnd(skeleton_clipper, slot);
            continue;
        }

        uint32_t batch_vindex_start = vindex;

        spColor* color         = 0x0;
        uint16_t* indices      = 0;
        uint32_t vertex_count  = 0;
        uint32_t indices_count = 0;
        float* uvs             = 0;
        float* vertices        = 0;
        spAttachmentType type = attachment->type;
        // Fill the vertices array depending on the type of attachment
        //Texture* texture = 0;
        if (type == SP_ATTACHMENT_REGION)
        {
            // Cast to an spRegionAttachment so we can get the rendererObject
            // and compute the world vertices
            spRegionAttachment* regionAttachment = (spRegionAttachment*)attachment;
            spColor* attachment_color = &regionAttachment->color;
            if (SkipInvisibleClippedAttachment(skeleton_clipper, slot, attachment_color->a))
            {
                continue;
            }

            // Computed the world vertices positions for the 4 vertices that make up
            // the rectangular region attachment. This assumes the world transform of the
            // bone to which the slot (and hence attachment) is attached has been calculated
            // before rendering via spSkeleton_updateWorldTransform
            spRegionAttachment_computeWorldVertices(regionAttachment, slot, scratch_vertex_floats.Begin(), 0, 2);

            vertex_count  = ATTACHMENT_REGION_VERTEX_COUNT;
            uvs           = regionAttachment->uvs;
            indices       = (uint16_t*) QUAD_INDICES;
            indices_count = ATTACHMENT_REGION_INDEX_COUNT;
            color         = attachment_color;
            vertices      = scratch_vertex_floats.Begin();
        }
        else if (type == SP_ATTACHMENT_MESH)
        {
            // Cast to an spMeshAttachment so we can get the rendererObject
            // and compute the world vertices
            spMeshAttachment* mesh = (spMeshAttachment*) attachment;
            spColor* attachment_color = &mesh->color;

            if (SkipInvisibleClippedAttachment(skeleton_clipper, slot, attachment_color->a))
            {
                continue;
            }

            spVertexAttachment_computeWorldVertices(SUPER(mesh), slot, 0, mesh->super.worldVerticesLength, scratch_vertex_floats.Begin(), 0, 2);

            vertex_count  = SUPER(mesh)->worldVerticesLength / 2;
            uvs           = mesh->uvs;
            indices       = mesh->triangles;
            indices_count = mesh->trianglesCount;
            color         = attachment_color;
            vertices      = scratch_vertex_floats.Begin();
        }
        else if (type == SP_ATTACHMENT_CLIPPING)
        {
            // Clipper setup is very similar to this:
            // https://github.com/EsotericSoftware/spine-runtimes/blob/4.2/spine-sfml/c/src/spine/spine-sfml.cpp#L293
            spClippingAttachment* clip = (spClippingAttachment*) attachment;
            spSkeletonClipping_clipStart(skeleton_clipper, slot, clip);
            continue;
        }
        else
        {
            continue;
        }

        if (spSkeletonClipping_isClipping(skeleton_clipper))
        {
            spSkeletonClipping_clipTriangles(skeleton_clipper, vertices, vertex_count << 1, indices, indices_count, uvs, 2);

            vertices      = skeleton_clipper->clippedVertices->items;
            vertex_count  = skeleton_clipper->clippedVertices->size >> 1;
            uvs           = skeleton_clipper->clippedUVs->items;
            indices       = skeleton_clipper->clippedTriangles->items;
            indices_count = skeleton_clipper->clippedTriangles->size;
        }

        const VertexType slot_vertex = CreateSlotVertex<VertexType>(slot, color, skeleton_tint);

        for (int i = 0; i < indices_count; ++i)
        {
            int index = indices[i] << 1;
            WriteVertex(vertex_buffer[vindex++], slot_vertex, world, vertices + index, uvs + index);
        }

        if (draw_descs_out)
        {
            SpineDrawDesc desc = {};
            desc.m_VertexStart = batch_vindex_start;
            desc.m_BlendMode   = (uint32_t) slot->data->blendMode;
            desc.m_VertexCount = vindex - batch_vindex_start;
            draw_descs_out->Push(desc);
        }
        spSkeletonClipping_clipEnd(skeleton_clipper, slot);
    }

    spSkeletonClipping_clipEnd2(skeleton_clipper);

    uint32_t vcount = vertex_buffer.Size() - vindex_start;
    if (vcount)
    {
        assert(vcount == estimated_vcount);
    }

    return vcount;
}

uint32_t GenerateVertexData(dmArray<GuiSpineVertex>& vertex_buffer, const spSkeleton* skeleton, spSkeletonClipping* skeleton_clipper, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint, dmArray<SpineDrawDesc>* draw_descs_out)
{
    return GenerateVertexDataInternal(vertex_buffer, skeleton, skeleton_clipper, world, color_tint, draw_descs_out);
}

uint32_t GenerateVertexData(dmArray<SpineVertex>& vertex_buffer, const spSkeleton* skeleton, spSkeletonClipping* skeleton_clipper, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint, dmArray<SpineDrawDesc>* draw_descs_out)
{
    return GenerateVertexDataInternal(vertex_buffer, skeleton, skeleton_clipper, world, color_tint, draw_descs_out);
}

uint32_t GenerateIndexedVertexData(dmArray<SpineVertex>& vertex_buffer, dmArray<uint32_t>& index_buffer, const spSkeleton* skeleton, spSkeletonClipping* skeleton_clipper, const dmVMath::Matrix4& world, const dmVMath::Vector4& color_tint, dmArray<SpineIndexedDrawDesc>* draw_descs_out, dmArray<float>& scratch_vertex_floats)
{
    uint32_t vindex_start = vertex_buffer.Size();

    // A local copy, as the compiler has to assume that writing the byte colors of a vertex can change the referenced matrix
    const dmVMath::Matrix4 transform = world;
    const dmVMath::Vector4 skeleton_tint = dmVMath::MulPerElem(ToVector4(skeleton->color), color_tint);

    for (int s = 0; s < skeleton->slotsCount; ++s)
    {
        spSlot* slot = skeleton->drawOrder[s];
        spAttachment* attachment = slot->attachment;
        if (!attachment)
        {
            spSkeletonClipping_clipEnd(skeleton_clipper, slot);
            continue;
        }

        if (!HasRenderableAlpha(slot->color.a) || !slot->bone->active)
        {
            spSkeletonClipping_clipEnd(skeleton_clipper, slot);
            continue;
        }

        spColor* color = 0;
        uint16_t* indices = 0;
        uint32_t vertex_count = 0;
        uint32_t indices_count = 0;
        float* uvs = 0;
        float* vertices = 0;
        spAttachmentType type = attachment->type;

        if (type == SP_ATTACHMENT_REGION)
        {
            spRegionAttachment* regionAttachment = (spRegionAttachment*)attachment;
            spColor* attachment_color = &regionAttachment->color;
            if (SkipInvisibleClippedAttachment(skeleton_clipper, slot, attachment_color->a))
            {
                continue;
            }

            EnsureArraySize(scratch_vertex_floats, ATTACHMENT_REGION_NUM_FLOATS);
            spRegionAttachment_computeWorldVertices(regionAttachment, slot, scratch_vertex_floats.Begin(), 0, 2);

            vertex_count = ATTACHMENT_REGION_VERTEX_COUNT;
            uvs = regionAttachment->uvs;
            indices = (uint16_t*)QUAD_INDICES;
            indices_count = ATTACHMENT_REGION_INDEX_COUNT;
            color = attachment_color;
            vertices = scratch_vertex_floats.Begin();
        }
        else if (type == SP_ATTACHMENT_MESH)
        {
            spMeshAttachment* mesh = (spMeshAttachment*)attachment;
            spColor* attachment_color = &mesh->color;
            if (SkipInvisibleClippedAttachment(skeleton_clipper, slot, attachment_color->a))
            {
                continue;
            }

            EnsureArraySize(scratch_vertex_floats, mesh->super.worldVerticesLength);
            spVertexAttachment_computeWorldVertices(SUPER(mesh), slot, 0, mesh->super.worldVerticesLength, scratch_vertex_floats.Begin(), 0, 2);

            vertex_count = SUPER(mesh)->worldVerticesLength / 2;
            uvs = mesh->uvs;
            indices = mesh->triangles;
            indices_count = mesh->trianglesCount;
            color = attachment_color;
            vertices = scratch_vertex_floats.Begin();
        }
        else if (type == SP_ATTACHMENT_CLIPPING)
        {
            spClippingAttachment* clip = (spClippingAttachment*)attachment;
            spSkeletonClipping_clipStart(skeleton_clipper, slot, clip);
            continue;
        }
        else
        {
            continue;
        }

        if (spSkeletonClipping_isClipping(skeleton_clipper))
        {
            spSkeletonClipping_clipTriangles(skeleton_clipper, vertices, vertex_count << 1, indices, indices_count, uvs, 2);

            vertices = skeleton_clipper->clippedVertices->items;
            vertex_count = skeleton_clipper->clippedVertices->size >> 1;
            uvs = skeleton_clipper->clippedUVs->items;
            indices = skeleton_clipper->clippedTriangles->items;
            indices_count = skeleton_clipper->clippedTriangles->size;
        }

        const SpineVertex slot_vertex = CreateSlotVertex<SpineVertex>(slot, color, skeleton_tint);

        uint32_t vertex_base = EnsureArrayFitsNumberGeometric(vertex_buffer, vertex_count);
        uint32_t batch_index_start = EnsureArrayFitsNumberGeometric(index_buffer, indices_count);
        SpineVertex* out_vertices = vertex_buffer.Begin() + vertex_base;
        uint32_t* out_indices = index_buffer.Begin() + batch_index_start;
        for (uint32_t i = 0; i < vertex_count; ++i)
        {
            uint32_t index = i << 1;
            WriteVertex(out_vertices[i], slot_vertex, transform, vertices + index, uvs + index);
        }

        for (uint32_t i = 0; i < indices_count; ++i)
        {
            out_indices[i] = vertex_base + indices[i];
        }

        if (draw_descs_out)
        {
            SpineIndexedDrawDesc desc = {};
            desc.m_IndexStart = batch_index_start;
            desc.m_IndexCount = indices_count;
            desc.m_BlendMode = (uint32_t)slot->data->blendMode;
            draw_descs_out->Push(desc);
        }

        spSkeletonClipping_clipEnd(skeleton_clipper, slot);
    }

    spSkeletonClipping_clipEnd2(skeleton_clipper);

    return vertex_buffer.Size() - vindex_start;
}

void MergeDrawDescs(const dmArray<SpineDrawDesc>& src, dmArray<SpineDrawDesc>& dst)
{
    dst.SetCapacity(src.Size());
    dst.SetSize(src.Size());

    if (src.Size() == 0)
    {
        return;
    }

    SpineDrawDesc* current_draw_desc = dst.Begin();
    *current_draw_desc = src[0];

    // If we are using "inherit" blending mode, we need to produce render objects based
    // on the blend mode. If two consecutive draws have the same blend mode, we can merge them.
    for (int i = 1; i < src.Size(); ++i)
    {
        if (current_draw_desc->m_BlendMode == src[i].m_BlendMode)
        {
            current_draw_desc->m_VertexCount += src[i].m_VertexCount;
        }
        else
        {
            current_draw_desc++;
            *current_draw_desc = src[i];
        }
    }
    uint32_t trimmed_size = current_draw_desc - dst.Begin() + 1;
    dst.SetSize(trimmed_size);
}

void MergeIndexedDrawDescs(const dmArray<SpineIndexedDrawDesc>& src, dmArray<SpineIndexedDrawDesc>& dst)
{
    if (dst.Capacity() < src.Size())
    {
        uint32_t new_capacity = dmMath::Max(src.Size(), dmMath::Max(16U, dst.Capacity() * 2));
        dst.SetCapacity(new_capacity);
    }
    dst.SetSize(src.Size());

    if (src.Size() == 0)
    {
        return;
    }

    SpineIndexedDrawDesc* current_draw_desc = dst.Begin();
    *current_draw_desc = src[0];

    for (int i = 1; i < src.Size(); ++i)
    {
        if (current_draw_desc->m_BlendMode == src[i].m_BlendMode)
        {
            current_draw_desc->m_IndexCount += src[i].m_IndexCount;
        }
        else
        {
            current_draw_desc++;
            *current_draw_desc = src[i];
        }
    }

    uint32_t trimmed_size = current_draw_desc - dst.Begin() + 1;
    dst.SetSize(trimmed_size);
}

} // dmSpine
