// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#pragma once

#include <dmsdk/dlib/hashtable.h>

namespace spine
{
    class Attachment;
}

namespace dmSpine
{
    // Shared by all models using this scene generation. Only imported
    // single-frame regions have immutable local corners and atlas UVs.
    struct RegionQuad
    {
        float    m_X[4];
        float    m_Y[4];
        uint16_t m_UV[8];
    };

    typedef dmHashTable<uintptr_t, RegionQuad> RegionQuads;

    void AddRegionQuad(RegionQuads& quads, spine::Attachment* attachment);
}
