// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#include <common/geometry.h>
#include <dmsdk/dlib/simd.h>
#include <spine/MathUtil.h>
#include <float.h>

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

    static inline dsimd_float4_t TransformAxis(dsimd_float4_t x, dsimd_float4_t y, float a, float b, float translation)
    {
        return SimdAdd(SimdAdd(SimdMul(x, SimdSplat(a)), SimdMul(y, SimdSplat(b))), SimdSplat(translation));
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
        dsimd_float4_t min_x = SimdSplat(FLT_MAX), min_y = min_x;
        dsimd_float4_t max_x = SimdSplat(-FLT_MAX), max_y = max_x;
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

            const spine::RTTI& type = attachment->getRTTI();
            const GeometryType kind = GetGeometryType(type);
            if (kind == GEOMETRY_REGION || (kind == GEOMETRY_OTHER && type.instanceOf(spine::RegionAttachment::rtti)))
            {
                // Bounds are independent of winding. Use all four corners of
                // the applied sequence frame directly, without a scratch quad.
                const float* offsets = static_cast<spine::RegionAttachment*>(attachment)->getOffsets(pose).buffer();
                dsimd_float4_t x, y;
                SimdUnzip(SimdLoad(offsets), SimdLoad(offsets + 4), &x, &y);
                spine::BonePose& bone = slot.getBone().getAppliedPose();
                const dsimd_float4_t wx = TransformAxis(x, y, bone.getA(), bone.getB(), bone.getWorldX());
                const dsimd_float4_t wy = TransformAxis(x, y, bone.getC(), bone.getD(), bone.getWorldY());
                min_x = SimdMin(min_x, wx);
                min_y = SimdMin(min_y, wy);
                max_x = SimdMax(max_x, wx);
                max_y = SimdMax(max_y, wy);
                continue;
            }

            if (kind != GEOMETRY_MESH && !type.instanceOf(spine::MeshAttachment::rtti))
                continue;

            spine::MeshAttachment* mesh = static_cast<spine::MeshAttachment*>(attachment);
            const size_t length = mesh->getWorldVerticesLength();
            if (!length)
                continue;

            // Hidden meshes still contribute to culling, but drawing skips them.
            float* positions;
            if (mesh_vertices && kind == GEOMETRY_MESH && IsMeshDrawable(pose, mesh->getColor(), mesh->getTriangles()))
            {
                positions = mesh_vertices->Append(length);
            }
            else
            {
                positions = scratch.setSize(length, 0).buffer();
            }
            mesh->computeWorldVertices(*skeleton, slot, 0, length, positions, 0, 2);

            size_t j = 0;
            for (; j + 7 < length; j += 8)
            {
                dsimd_float4_t x, y;
                SimdUnzip(SimdLoad(positions + j), SimdLoad(positions + j + 4), &x, &y);
                min_x = SimdMin(min_x, x);
                min_y = SimdMin(min_y, y);
                max_x = SimdMax(max_x, x);
                max_y = SimdMax(max_y, y);
            }
            for (; j < length; j += 2)
            {
                bounds.minX = spine::MathUtil::min(bounds.minX, positions[j]);
                bounds.minY = spine::MathUtil::min(bounds.minY, positions[j + 1]);
                bounds.maxX = spine::MathUtil::max(bounds.maxX, positions[j]);
                bounds.maxY = spine::MathUtil::max(bounds.maxY, positions[j + 1]);
            }
        }

        bounds.minX = spine::MathUtil::min(bounds.minX, SimdReduceMin(min_x));
        bounds.minY = spine::MathUtil::min(bounds.minY, SimdReduceMin(min_y));
        bounds.maxX = spine::MathUtil::max(bounds.maxX, SimdReduceMax(max_x));
        bounds.maxY = spine::MathUtil::max(bounds.maxY, SimdReduceMax(max_y));
        SimdFinish();

        // Match the min + extent rounding of the SDK bounds API.
        if (bounds.minX <= bounds.maxX && bounds.minY <= bounds.maxY)
        {
            bounds.maxX = bounds.minX + (bounds.maxX - bounds.minX);
            bounds.maxY = bounds.minY + (bounds.maxY - bounds.minY);
        }
    }

}
