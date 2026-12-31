// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#pragma once

#include <stdint.h>
#include <spine/Array.h>

namespace dmSpine
{
    static const uint32_t GEOMETRY_CACHE_IDLE_FRAMES = 60;

    // One world owns the positions. Each component keeps offsets so growing
    // the buffer during culling cannot invalidate an earlier component.
    struct FrameMeshCache
    {
        FrameMeshCache() : m_Vertices(0), m_LowUsageFrames(0)
        {
        }

        ~FrameMeshCache()
        {
            delete m_Vertices;
        }

        size_t Size() const
        {
            return m_Vertices ? m_Vertices->size() : 0;
        }

        size_t Capacity() const
        {
            return m_Vertices ? m_Vertices->getCapacity() : 0;
        }

        void BeginFrame();

        float* Append(size_t count)
        {
            if (!m_Vertices)
            {
                m_Vertices = new spine::Array<float>();
            }

            size_t start = m_Vertices->size();
            return m_Vertices->setSize(start + count, 0).buffer() + start;
        }

        float* At(size_t start)
        {
            return m_Vertices->buffer() + start;
        }

        private:
        FrameMeshCache(const FrameMeshCache&);
        FrameMeshCache& operator=(const FrameMeshCache&);

        spine::Array<float>* m_Vertices;
        uint32_t             m_LowUsageFrames;
    };

    // Bounds include transparent attachments. Mesh positions only include
    // drawable meshes. The packed vertices also depend on slot colors.
    struct ModelGeometry
    {
        size_t   m_MeshFloatStart;
        size_t   m_MeshFloatCount;
        uint32_t m_DrawnFrameId;
        bool     m_Invalidated;
        bool     m_BoundsValid;

        void Invalidate()
        {
            m_MeshFloatCount = 0;
            m_BoundsValid = false;
            // Keep the visibility hint for the next bounds calculation.
            m_Invalidated = true;
        }

        void InvalidateColor(bool visibility_changed)
        {
            if (visibility_changed)
            {
                m_MeshFloatCount = 0;
            }
            m_Invalidated = true;
        }

        bool IsRepeat(uint32_t frame) const
        {
            return !m_Invalidated && m_DrawnFrameId == frame;
        }

        bool BeginDraw(uint32_t frame)
        {
            bool repeat = IsRepeat(frame);
            m_DrawnFrameId = frame;
            m_Invalidated = false;
            return repeat;
        }

        float* Positions(FrameMeshCache& cache) const
        {
            return m_MeshFloatCount ? cache.At(m_MeshFloatStart) : 0;
        }

    };
}
