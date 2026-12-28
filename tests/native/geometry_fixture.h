// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#pragma once

#include <spine/spine.h>
#include <common/geometry.h>

struct GeometryFixture
{
    spine::TextureRegion     m_Region;
    spine::SkeletonData      m_Data;
    dmSpine::FrameMeshCache  m_Cache;
    dmSpine::GeometryContext m_Context;

    GeometryFixture()
    {
        using namespace spine;
        m_Region.setU2(1);
        m_Region.setV2(1);
        m_Data.getBones().add(new BoneData(0, "root", 0));
        m_Data.setDefaultSkin(new Skin("default"));
        m_Data.getSkins().add(m_Data.getDefaultSkin());
    }

    spine::SlotData* AddSlot(const char* name, int bone_index)
    {
        using namespace spine;
        int index = (int)m_Data.getSlots().size();
        SlotData* slot = new SlotData(index, name, *m_Data.getBones()[bone_index]);
        slot->setAttachmentName(name);
        m_Data.getSlots().add(slot);
        return slot;
    }

    spine::MeshAttachment* AddMesh(const char* name, float x)
    {
        using namespace spine;
        SlotData* slot = AddSlot(name, 0);
        Sequence* sequence = new Sequence(1, false);
        sequence->getRegions()[0] = &m_Region;
        MeshAttachment* mesh = new MeshAttachment(name, sequence);
        mesh->setWorldVerticesLength(6);
        mesh->getVertices().setSize(6, 0);
        mesh->getVertices()[0] = x;
        mesh->getVertices()[5] = 4;
        mesh->getRegionUVs().setSize(6, 0);
        mesh->getTriangles().add(0);
        mesh->getTriangles().add(1);
        mesh->getTriangles().add(2);
        mesh->updateSequence();
        m_Data.getDefaultSkin()->setAttachment(slot->getIndex(), name, mesh);
        return mesh;
    }

};
