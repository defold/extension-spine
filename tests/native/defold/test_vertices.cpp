// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#include <assert.h>
#include <math.h>
#include <string.h>
#include <common/vertices.h>
#include "../geometry_fixture.h"

using namespace dmSpine;
using namespace spine;

namespace spine
{
    SpineExtension* getDefaultExtension()
    {
        return new DefaultSpineExtension();
    }

}

static bool Near(float a, float b)
{
    return fabsf(a - b) < 0.00001f;
}

// Clip a textured triangle at x = 0. The region following the end slot lies
// entirely outside the mask and must still contribute its full quad.
static void TestVertexWriters()
{
    GeometryFixture f;
    f.m_Data.getBones().add(new BoneData(1, "mask", f.m_Data.getBones()[0]));
    SlotData* mask = f.AddSlot("mask", 1);
    ClippingAttachment* clip = new ClippingAttachment("mask");
    clip->setWorldVerticesLength(8);
    const float mask_vertices[] = { 0, -1, 0, 5, 5, 5, 5, -1 };
    for (float v : mask_vertices)
    {
        clip->getVertices().add(v);
    }

    f.m_Data.getDefaultSkin()->setAttachment(mask->getIndex(), "mask", clip);

    MeshAttachment* mesh = f.AddMesh("triangle", -4);
    clip->setEndSlot(f.m_Data.getSlots()[1]);
    mesh->getVertices()[2] = mesh->getVertices()[4] = 4;
    mesh->getRegionUVs()[2] = mesh->getRegionUVs()[4] = mesh->getRegionUVs()[5] = 1;
    mesh->updateSequence();
    mesh->getColor().set(1, 1, 0.5f, 0.5f);

    SlotData* outside = f.AddSlot("outside", 0);
    Sequence* sequence = new Sequence(1, false);
    sequence->getRegions()[0] = &f.m_Region;
    RegionAttachment* quad = new RegionAttachment("outside", sequence);
    quad->setX(-8);
    quad->setWidth(2);
    quad->setHeight(2);
    quad->updateSequence();
    f.m_Data.getDefaultSkin()->setAttachment(outside->getIndex(), "outside", quad);

    Skeleton skeleton(f.m_Data);
    // A transparent clipping slot still masks the triangle while its bone is active.
    skeleton.getSlots()[0]->getPose().getColor().a = 0;
    skeleton.getColor().set(0.5f, 1, 1, 0.5f);
    SlotPose& pose = skeleton.getSlots()[1]->getPose();
    pose.getColor().set(1, 0.25f, 1, 1);
    pose.setHasDarkColor(true);
    pose.getDarkColor().set(0.25f, 0.5f, 0.75f, 1);
    skeleton.updateWorldTransform(Physics_None);

    const dmVMath::Matrix4 world = dmVMath::Matrix4::translation(dmVMath::Vector3(10, -3, 5));
    const dmVMath::Vector4 tint(0.25f, 0.5f, 0.75f, 0.875f);
    dmArray<SpineVertex> indexed, expanded;
    dmArray<GuiSpineVertex> gui;
    dmArray<uint32_t> indices;
    dmArray<SpineIndexedDrawDesc> draws;
    // Start near the end of a 16-bit batch, with indices already in the pass.
    const uint32_t base = 65534;
    EnsureArrayFitsNumberGeometric(indexed, base);
    EnsureArrayFitsNumberGeometric(indices, 3);
    indices[0] = 2;
    indices[1] = 1;
    indices[2] = 0;
    GenerateIndexedVertexData(indexed, indices, &skeleton, &f.m_Context, world, tint, &draws, 0, 0);
    GenerateVertexData(expanded, &skeleton, &f.m_Context, world, tint);
    GenerateVertexData(gui, &skeleton, 0, world, tint);
    assert(indexed.Size() == base + 8 && indices.Size() == 15);
    assert(indices[0] == 2 && indices[1] == 1 && indices[2] == 0);
    assert(expanded.Size() == 12 && gui.Size() == 12);
    assert(draws.Size() == 1 && draws[0].m_IndexStart == 3 && draws[0].m_IndexCount == 12);

    uint32_t used = 0;
    for (uint32_t i = 0; i < expanded.Size(); ++i)
    {
        uint32_t index = indices[3 + i];
        assert(index >= base && index < indexed.Size());
        used |= 1u << (index - base);
        const SpineVertex& v = expanded[i];
        assert(memcmp(&indexed[index], &v, sizeof(v)) == 0);
        const GuiSpineVertex& g = gui[i];
        assert(g.x == v.x && g.y == v.y && g.z == v.z && g.page_index == v.page_index);
        assert(Near(g.u, v.u / 65535.f) && Near(g.v, v.v / 65535.f));
        assert(v.color.r == roundf(g.r * 255) && v.color.g == roundf(g.g * 255));
        assert(v.color.b == roundf(g.b * 255) && v.color.a == roundf(g.a * 255));
        assert(v.darkcolor.a == 255);
        assert(v.z == 5 && v.page_index == 0);
        if (i < 6)
        {
            // Cutting the triangle creates new vertices at u = 0.5.
            assert(Near(v.x, 10) || Near(v.x, 14));
            assert(Near(g.u, (v.x - 6) / 8) && Near(g.v, (v.y + 3) / 4));
            assert(g.r == 0.5f * 0.25f && g.g == 0.25f * 0.5f);
            assert(g.b == 0.5f * 0.75f && g.a == 0.25f * 0.875f);
            assert(v.darkcolor.r == 64 && v.darkcolor.g == 128 && v.darkcolor.b == 191);
        }
        else
        {
            assert(Near(v.x, 1) || Near(v.x, 3));
            assert(v.darkcolor.r == 0 && v.darkcolor.g == 0 && v.darkcolor.b == 0);
        }
    }

    assert(used == 0xff);

    // Per-model ranges stay separate for caching. Only matching blend modes
    // may coalesce when the pass is submitted.
    outside->setBlendMode(BlendMode_Additive);
    GenerateIndexedVertexData(indexed, indices, &skeleton, &f.m_Context, world, tint, &draws, 0, 0);
    assert(draws.Size() == 3 && draws[1].m_IndexStart == 15 && draws[1].m_IndexCount == 6);
    assert(indices.Size() == 27 && indexed.Size() == base + 16);
    for (uint32_t i = 3; i < 15; ++i)
    {
        assert(indices[i + 12] == indices[i] + 8);
    }

    MergeIndexedDrawDescs(draws);
    assert(draws.Size() == 2);
    assert(draws[0].m_BlendMode == BlendMode_Normal && draws[0].m_IndexStart == 3 && draws[0].m_IndexCount == 18);
    assert(draws[1].m_BlendMode == BlendMode_Additive && draws[1].m_IndexStart == 21 && draws[1].m_IndexCount == 6);

    // An inactive bone must stop clipping even if its attachment is still set.
    skeleton.getBones()[1]->setActive(false);
    indexed.SetSize(0);
    indices.SetSize(0);
    GenerateIndexedVertexData(indexed, indices, &skeleton, &f.m_Context, world, tint, 0, 0, 0);
    assert(indexed.Size() == 7 && indices.Size() == 9 && Near(indexed[indices[0]].x, 6));
}

int main()
{
    Bone::setYDown(false);
    TestVertexWriters();
    return 0;
}
