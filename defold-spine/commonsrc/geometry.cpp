// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#include <common/geometry.h>
#include <spine/MathUtil.h>
#include <float.h>
#include <string.h>

namespace dmSpine
{
    void FrameMeshCache::BeginFrame()
    {
        if (!m_Vertices)
        {
            return;
        }

        // clear() retains a Spine array's allocation. Release an idle buffer, or
        // resize a persistent smaller workload, only after the grace period.
        size_t used = Size();
        m_LowUsageFrames = used <= Capacity() / 4 ? m_LowUsageFrames + 1 : 0;
        if (m_LowUsageFrames >= GEOMETRY_CACHE_IDLE_FRAMES)
        {
            delete m_Vertices;
            m_Vertices = used ? new spine::Array<float>(used) : 0;
            m_LowUsageFrames = 0;
        }
        else
        {
            m_Vertices->clear();
        }
    }

    void GetModelBounds(spine::Skeleton* skeleton, SpineModelBounds& bounds, spine::Array<float>& scratch,
                        FrameMeshCache& cache, ModelGeometry& geometry, uint32_t previous_frame)
    {
        geometry.m_MeshFloatStart = cache.Size();
        GetSkeletonBounds(skeleton, bounds, scratch, previous_frame && geometry.m_DrawnFrameId == previous_frame ? &cache : 0);
        geometry.m_MeshFloatCount = cache.Size() - geometry.m_MeshFloatStart;
    }

    // Called only when a visible batch outgrows its buffer. Count the same
    // attachments as GenerateGeometry without computing positions a second time.
    uint32_t CountUnclippedVertices(spine::Skeleton* skeleton)
    {
        if (!skeleton)
            return 0;

        uint64_t count = 0;
        spine::Array<spine::Slot*>& slots = skeleton->getDrawOrder().getAppliedPose();
        for (size_t i = 0; i < slots.size(); ++i)
        {
            spine::Slot& slot = *slots[i];
            spine::SlotPose& pose = slot.getAppliedPose();
            spine::Attachment* attachment = pose.getAttachment();
            if (!attachment || !slot.getBone().isActive())
                continue;

            const spine::RTTI& type = attachment->getRTTI();
            const GeometryType kind = GetGeometryType(type);
            if (kind == GEOMETRY_REGION)
            {
                spine::RegionAttachment* region = static_cast<spine::RegionAttachment*>(attachment);
                if (pose.getColor().a != 0 && region->getColor().a != 0)
                    count += 4;
            }
            else if (kind == GEOMETRY_MESH)
            {
                spine::MeshAttachment* mesh = static_cast<spine::MeshAttachment*>(attachment);
                if (IsMeshDrawable(pose, mesh->getColor(), mesh->getTriangles()))
                    count += mesh->getWorldVerticesLength() / 2;
            }
            else if (type.isExactly(spine::ClippingAttachment::rtti))
            {
                // A transparent mask can still change the output size.
                return 0;
            }
        }
        return count > UINT32_MAX ? 0 : (uint32_t)count;
    }

    void GetSkeletonBounds(spine::Skeleton* skeleton, SpineModelBounds& bounds, spine::Array<float>& scratch, FrameMeshCache* mesh_vertices)
    {
        bounds.minX = bounds.minY = FLT_MAX;
        bounds.maxX = bounds.maxY = -FLT_MAX;
        if (!skeleton)
        {
            return;
        }

        // Unclipped bounds conservatively include transparent attachments. Keep
        // mesh positions in the same order used by GenerateGeometry for this pose.
#if defined(__clang__) || defined(__GNUC__)
        typedef float Bounds4 __attribute__((vector_size(16)));
        Bounds4 low = { FLT_MAX, FLT_MAX, FLT_MAX, FLT_MAX };
        Bounds4 high = { -FLT_MAX, -FLT_MAX, -FLT_MAX, -FLT_MAX };
#endif
        spine::Array<spine::Slot*>& slots = skeleton->getDrawOrder().getAppliedPose();
        for (size_t i = 0; i < slots.size(); ++i)
        {
            spine::Slot& slot = *slots[i];
            spine::SlotPose& pose = slot.getAppliedPose();
            spine::Attachment* attachment = pose.getAttachment();
            if (!attachment || !slot.getBone().isActive())
            {
                continue;
            }

            size_t length;
            float* positions;
            const spine::RTTI& type = attachment->getRTTI();
            const GeometryType kind = GetGeometryType(type);
            if (kind == GEOMETRY_MESH || (kind == GEOMETRY_OTHER && type.instanceOf(spine::MeshAttachment::rtti)))
            {
                spine::MeshAttachment* mesh = static_cast<spine::MeshAttachment*>(attachment);
                length = mesh->getWorldVerticesLength();
                if (!length)
                {
                    continue;
                }

                // Hidden meshes still contribute to culling, but drawing skips them.
                if (mesh_vertices && kind == GEOMETRY_MESH && IsMeshDrawable(pose, mesh->getColor(), mesh->getTriangles()))
                {
                    positions = mesh_vertices->Append(length);
                }
                else
                {
                    positions = scratch.setSize(length, 0).buffer();
                }

                mesh->computeWorldVertices(*skeleton, slot, 0, length, positions, 0, 2);
            }
            else if (kind == GEOMETRY_REGION || type.instanceOf(spine::RegionAttachment::rtti))
            {
                spine::RegionAttachment* region = static_cast<spine::RegionAttachment*>(attachment);
                length = 8;
                positions = scratch.setSize(length, 0).buffer();
                region->computeWorldVertices(slot, region->getOffsets(pose), scratch, 0, 2);
            }
            else
            {
                continue;
            }

            size_t j = 0;
#if defined(__clang__) || defined(__GNUC__)
            // Process two XY pairs at a time, including unaligned mesh slices.
            for (; j + 3 < length; j += 4)
            {
                Bounds4 xy;
                memcpy(&xy, positions + j, sizeof(xy));
                low = low < xy ? low : xy;
                high = high > xy ? high : xy;
            }

#endif
            for (; j < length; j += 2)
            {
                bounds.minX = spine::MathUtil::min(bounds.minX, positions[j]);
                bounds.minY = spine::MathUtil::min(bounds.minY, positions[j + 1]);
                bounds.maxX = spine::MathUtil::max(bounds.maxX, positions[j]);
                bounds.maxY = spine::MathUtil::max(bounds.maxY, positions[j + 1]);
            }
        }

#if defined(__clang__) || defined(__GNUC__)
        bounds.minX = spine::MathUtil::min(bounds.minX, spine::MathUtil::min(low[0], low[2]));
        bounds.minY = spine::MathUtil::min(bounds.minY, spine::MathUtil::min(low[1], low[3]));
        bounds.maxX = spine::MathUtil::max(bounds.maxX, spine::MathUtil::max(high[0], high[2]));
        bounds.maxY = spine::MathUtil::max(bounds.maxY, spine::MathUtil::max(high[1], high[3]));
#endif
        // Match the min + extent rounding of the SDK bounds API.
        if (bounds.minX <= bounds.maxX && bounds.minY <= bounds.maxY)
        {
            bounds.maxX = bounds.minX + (bounds.maxX - bounds.minX);
            bounds.maxY = bounds.minY + (bounds.maxY - bounds.minY);
        }
    }

}
