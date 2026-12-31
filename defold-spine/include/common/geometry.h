// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#pragma once

#include <common/mesh_cache.h>
#include <dmsdk/dlib/simd.h>
#include <spine/SkeletonClipping.h>
#include <spine/Bone.h>
#include <spine/ClippingAttachment.h>
#include <spine/MeshAttachment.h>
#include <spine/RegionAttachment.h>
#include <spine/Skeleton.h>
#include <spine/Slot.h>
#include <spine/SlotData.h>

namespace dmSpine
{
    struct RegionQuad;

    // Temporary storage shared by successive bounds and draw calls in one context.
    struct GeometryContext
    {
        spine::Array<float>             m_Positions;
        spine::SkeletonClipping         m_Clipper;
        spine::Array<const RegionQuad*> m_QuadRun;
    };

    struct SpineModelBounds
    {
        float minX;
        float minY;
        float maxX;
        float maxY;
    };

    void GetSkeletonBounds(spine::Skeleton* skeleton, SpineModelBounds& bounds, spine::Array<float>& scratch, FrameMeshCache* mesh_vertices);
    void GetModelBounds(spine::Skeleton* skeleton, SpineModelBounds& bounds, spine::Array<float>& scratch,
                        FrameMeshCache& cache, ModelGeometry& geometry, uint32_t previous_frame);
    uint32_t CountUnclippedVertices(spine::Skeleton* skeleton);

    // Match Spine's x*a + y*b + translation, including the fused first
    // product on ARM64. Bounds and rendering must use the same corners.
    static inline dsimd_float4_t TransformBoneAxis(dsimd_float4_t x, dsimd_float4_t y, float a, float b, float translation)
    {
        return SimdAdd(SimdMulAdd(x, SimdSplat(a), SimdMul(y, SimdSplat(b))), SimdSplat(translation));
    }

    enum GeometryType
    {
        GEOMETRY_REGION,
        GEOMETRY_MESH,
        GEOMETRY_OTHER
    };

    static inline GeometryType GetGeometryType(const spine::RTTI& type)
    {
        // Built-in attachments share their static RTTI object. Fall back to the
        // public name comparison when the type comes from another module.
        if (&type == &spine::RegionAttachment::rtti)
        {
            return GEOMETRY_REGION;
        }

        if (&type == &spine::MeshAttachment::rtti)
        {
            return GEOMETRY_MESH;
        }

        if (type.isExactly(spine::RegionAttachment::rtti))
        {
            return GEOMETRY_REGION;
        }

        if (type.isExactly(spine::MeshAttachment::rtti))
        {
            return GEOMETRY_MESH;
        }

        return GEOMETRY_OTHER;
    }

    struct SlotGeometry
    {
        float*         m_Positions;
        float*         m_UVs;
        uint16_t*      m_Indices;
        size_t         m_VertexCount;
        size_t         m_IndexCount;
    };

    static inline bool HasVisibleTriangles(const spine::Color& color, const spine::Array<unsigned short>& triangles)
    {
        return color.a != 0 && triangles.size() != 0;
    }

    static inline bool IsMeshDrawable(spine::SlotPose& pose, const spine::Color& color, const spine::Array<unsigned short>& triangles)
    {
        return pose.getColor().a != 0 && HasVisibleTriangles(color, triangles);
    }

    // Only the indexed model writer consumes runs. Other writers process
    // individual slots with float UVs and the original corner transforms.
    template <typename Writer>
    static inline bool WriteRegionRun(Writer&, spine::Slot**, size_t, GeometryContext&, size_t&)
    {
        return true;
    }

    // Read the public attachment data directly into Defold buffers. The scratch
    // positions, sequence UVs and clipped arrays are borrowed for one slot only.
    template <typename Writer>
    static bool GenerateGeometry(Writer& writer, spine::Skeleton& skeleton, GeometryContext& context,
                                 float* mesh_vertices, size_t mesh_float_count)
    {
        static uint16_t quad_indices[] = { 0, 1, 2, 2, 3, 0 };
        spine::SkeletonClipping& clipper = context.m_Clipper;
        spine::Array<float>& scratch = context.m_Positions;
        spine::Array<spine::Slot*>& slots = skeleton.getDrawOrder().getAppliedPose();
        for (size_t i = 0; i < slots.size(); ++i)
        {
            spine::Slot& slot = *slots[i];
            spine::SlotPose& pose = slot.getAppliedPose();
            spine::Attachment* attachment = pose.getAttachment();
            if (!attachment || !slot.getBone().isActive())
            {
                clipper.clipEnd(slot);
                continue;
            }

            SlotGeometry geometry;
            const spine::Color* color;
            const spine::RTTI& type = attachment->getRTTI();
            const GeometryType kind = GetGeometryType(type);
            if (kind == GEOMETRY_REGION)
            {
                if (!clipper.isClipping())
                {
                    size_t written = 0;
                    if (!WriteRegionRun(writer, slots.buffer() + i, slots.size() - i, context, written))
                        return false;
                    if (written)
                    {
                        i += written - 1;
                        continue;
                    }
                }

                spine::RegionAttachment* region = static_cast<spine::RegionAttachment*>(attachment);
                color = &region->getColor();
                if (pose.getColor().a == 0 || color->a == 0)
                {
                    clipper.clipEnd(slot);
                    continue;
                }

                spine::Sequence& sequence = region->getSequence();
                int frame = sequence.resolveIndex(pose);
                scratch.setSize(8, 0);
                region->computeWorldVertices(slot, sequence.getOffsets(frame), scratch, 0, 2);
                geometry.m_Positions = scratch.buffer();
                geometry.m_UVs = sequence.getUVs(frame).buffer();
                geometry.m_Indices = quad_indices;
                geometry.m_VertexCount = 4;
                geometry.m_IndexCount = 6;
            }
            else if (kind == GEOMETRY_MESH)
            {
                spine::MeshAttachment* mesh = static_cast<spine::MeshAttachment*>(attachment);
                size_t length = mesh->getWorldVerticesLength();
                color = &mesh->getColor();
                spine::Array<unsigned short>& triangles = mesh->getTriangles();
                // Consume exactly the same meshes that were saved during culling.
                if (!length || !IsMeshDrawable(pose, *color, triangles))
                {
                    clipper.clipEnd(slot);
                    continue;
                }

                if (length > mesh_float_count)
                {
                    mesh_vertices = 0;
                }

                geometry.m_Positions = mesh_vertices;
                if (mesh_vertices)
                {
                    mesh_vertices += length;
                    mesh_float_count -= length;
                }

                if (!geometry.m_Positions)
                {
                    geometry.m_Positions = scratch.setSize(length, 0).buffer();
                    mesh->computeWorldVertices(skeleton, slot, 0, length, geometry.m_Positions, 0, 2);
                }

                spine::Sequence& sequence = mesh->getSequence();
                geometry.m_UVs = sequence.getUVs(sequence.resolveIndex(pose)).buffer();
                geometry.m_Indices = triangles.buffer();
                geometry.m_VertexCount = length / 2;
                geometry.m_IndexCount = triangles.size();
            }
            else
            {
                // An invisible clipping attachment can still mask the following slots.
                if (type.isExactly(spine::ClippingAttachment::rtti))
                {
                    clipper.clipStart(skeleton, slot, static_cast<spine::ClippingAttachment*>(attachment));
                }
                else if (pose.getColor().a == 0)
                {
                    clipper.clipEnd(slot);
                }

                continue;
            }

            if (clipper.isClipping())
            {
                clipper.clipTriangles(geometry.m_Positions, geometry.m_Indices, geometry.m_IndexCount, geometry.m_UVs, 2);
                geometry.m_Positions = clipper.getClippedVertices().buffer();
                geometry.m_UVs = clipper.getClippedUVs().buffer();
                geometry.m_Indices = clipper.getClippedTriangles().buffer();
                geometry.m_VertexCount = clipper.getClippedVertices().size() / 2;
                geometry.m_IndexCount = clipper.getClippedTriangles().size();
            }

            if (geometry.m_VertexCount && geometry.m_IndexCount &&
                !writer.Write(geometry, slot, *color))
            {
                clipper.clipEnd();
                return false;
            }

            clipper.clipEnd(slot);
        }

        clipper.clipEnd();
        return true;
    }

}
