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

    spine::RegionAttachment* AddRegion(const char* name, float x, int frames = 1)
    {
        using namespace spine;
        SlotData* slot = AddSlot(name, 0);
        Sequence* sequence = new Sequence(frames, frames > 1);
        for (int i = 0; i < frames; ++i)
            sequence->getRegions()[i] = &m_Region;
        RegionAttachment* region = new RegionAttachment(name, sequence);
        region->setX(x);
        region->setWidth(2);
        region->setHeight(2);
        region->updateSequence();
        m_Data.getDefaultSkin()->setAttachment(slot->getIndex(), name, region);
        return region;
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

// A mask cuts the triangle at x = 0. Its end slot leaves the quad intact.
struct ClippedGeometryFixture : GeometryFixture
{
    spine::SlotData*         m_Outside;
    spine::RegionAttachment* m_Quad;

    ClippedGeometryFixture()
    {
        using namespace spine;
        m_Data.getBones().add(new BoneData(1, "mask", m_Data.getBones()[0]));
        SlotData* mask = AddSlot("mask", 1);
        ClippingAttachment* clip = new ClippingAttachment("mask");
        clip->setWorldVerticesLength(8);
        const float mask_vertices[] = { 0, -1, 0, 5, 5, 5, 5, -1 };
        for (float v : mask_vertices)
        {
            clip->getVertices().add(v);
        }

        m_Data.getDefaultSkin()->setAttachment(mask->getIndex(), "mask", clip);

        MeshAttachment* mesh = AddMesh("triangle", -4);
        clip->setEndSlot(m_Data.getSlots()[1]);
        mesh->getVertices()[2] = mesh->getVertices()[4] = 4;
        mesh->getRegionUVs()[2] = mesh->getRegionUVs()[4] = mesh->getRegionUVs()[5] = 1;
        mesh->updateSequence();
        mesh->getColor().set(1, 1, 0.5f, 0.5f);

        m_Quad = AddRegion("outside", -8);
        m_Outside = m_Data.getSlots()[2];
    }
};
