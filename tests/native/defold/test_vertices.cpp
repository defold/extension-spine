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

static uint64_t EstimateVertices(void* data, uint32_t)
{
    return *(const uint64_t*)data;
}

// Near completion, allow a small adjustment. With no estimate fall back
// to geometric growth. The dispatch tests check the actual scan count.
static void TestVertexReservation()
{
    uint64_t count = 11200;
    VertexReservation reservation = { EstimateVertices, &count };
    assert(GetVertexCapacity(0, 3, &reservation) == 11900);
    count = 12000;
    assert(GetVertexCapacity(11900, 11901, &reservation) == 13387);

    // The clipping fixture emits a clipped quad followed by a regular quad.
    // Count the reallocations for 1,000 masked models starting with no space.
    count = 0;
    uint32_t capacity = 0;
    uint32_t allocations = 0;
    for (uint32_t required = 4; required <= 8000; required += 4)
    {
        if (required > capacity)
        {
            capacity = GetVertexCapacity(capacity, required, &reservation);
            assert(capacity >= required);
            ++allocations;
        }
    }
    assert(allocations <= 10 && capacity <= 8192);

    // Ignore estimates that cannot fit a 32-bit upload and clamp headroom.
    count = UINT64_MAX;
    assert(GetVertexCapacity(0, 32, &reservation) == 32);
    const uint32_t limit = UINT32_MAX / sizeof(SpineVertex);
    assert(GetVertexCapacity(limit - 2, limit - 1, 0) == limit);
    assert(GetVertexCapacity(0, limit, 0) == limit);
    assert(GetVertexCapacity(limit, limit + 1, &reservation) == 0);
    assert(GetVertexCapacity(0, (uint64_t)UINT32_MAX + 2, 0) == 0);

    // Trigger an overflow with a tiny real buffer. Rejection must preserve it.
    dmArray<uint32_t> indices;
    indices.SetCapacity(1);
    indices.Push(42);
    assert(!EnsureArrayFitsNumberGeometric(indices, UINT32_MAX / sizeof(uint32_t)));
    assert(!EnsureArrayFitsNumberGeometric(indices, SIZE_MAX));
    assert(indices.Size() == 1 && indices.Capacity() == 1 && indices[0] == 42);
}

// Clip a textured triangle at x = 0. The region following the end slot lies
// entirely outside the mask and must still contribute its full quad.
static void TestVertexWriters()
{
    ClippedGeometryFixture f;
    RegionQuads quads;
    AddRegionQuad(quads, f.m_Quad);
    Skeleton skeleton(f.m_Data);
    // A transparent clipping slot still masks the triangle while its bone is active.
    skeleton.getSlots()[0]->getPose().getColor().a = 0;
    skeleton.getColor().set(0.5f, 1, 1, 0.5f);
    SlotPose& pose = skeleton.getSlots()[1]->getPose();
    pose.getColor().set(1, 0.25f, 1, 1);
    pose.setHasDarkColor(true);
    pose.getDarkColor().set(0.25f, 0.5f, 0.75f, 1);
    skeleton.updateWorldTransform(Physics_None);
    assert(CountUnclippedVertices(&skeleton) == 0);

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
    assert(GenerateIndexedVertexData(indexed, indices, &skeleton, &f.m_Context, world, tint, &draws, 0, 0, 0, &quads));
    GenerateVertexData(expanded, &skeleton, &f.m_Context, world, tint);
    GenerateVertexData(gui, &skeleton, 0, world, tint);
    assert(indexed.Size() == base + 8 && indices.Size() == 15);
    assert(indices[0] == 2 && indices[1] == 1 && indices[2] == 0);
    assert(expanded.Size() == 12 && gui.Size() == 12);
    assert(draws.Size() == 1 && draws[0].m_IndexStart == 3 && draws[0].m_IndexCount == 12);

    static_assert(sizeof(GuiSpineVertex) == 40, "GUI BoxVertex ABI");
    static_assert(sizeof(SpineVertex) == 28, "Indexed and non-indexed Spine vertex ABI");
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
    f.m_Outside->setBlendMode(BlendMode_Additive);
    assert(GenerateIndexedVertexData(indexed, indices, &skeleton, &f.m_Context, world, tint, &draws, 0, 0, 0, &quads));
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
    assert(CountUnclippedVertices(&skeleton) == 7);
    indexed.SetSize(0);
    indices.SetSize(0);
    assert(GenerateIndexedVertexData(indexed, indices, &skeleton, &f.m_Context, world, tint, 0, 0, 0, 0));
    assert(indexed.Size() == 7 && indices.Size() == 9 && Near(indexed[indices[0]].x, 6));
    f.m_Quad->getColor().a = 0;
    assert(CountUnclippedVertices(&skeleton) == 3);
    MeshAttachment* mesh = static_cast<MeshAttachment*>(pose.getAttachment());
    mesh->getTriangles().clear();
    assert(CountUnclippedVertices(&skeleton) == 0);
}

static uint64_t RecordReservation(void* data, uint32_t required)
{
    uint32_t& first = *(uint32_t*)data;
    if (!first)
        first = required;
    return required;
}

// Compare the indexed writer with and without prepared regions on the same
// applied pose. Only matrix arithmetic may differ in its last few bits.
static void CheckRegionRuns(Skeleton& skeleton, const RegionQuads& quads, uint32_t first_reservation, bool inherit)
{
    dmVMath::Matrix4 world = dmVMath::Matrix4::translation(dmVMath::Vector3(10, -3, 5));
    world.setCol0(dmVMath::Vector4(0.7f, -0.3f, 0.1f, 0));
    world.setCol1(dmVMath::Vector4(0.5f, 0.9f, -0.2f, 0));
    const dmVMath::Vector4 tint(0.25f, 0.5f, 0.75f, 0.875f);
    GeometryContext context;
    dmArray<SpineVertex> actual, reference;
    dmArray<uint32_t> indices, expected_indices;
    dmArray<SpineIndexedDrawDesc> draws, expected_draws;
    uint32_t required = 0;
    VertexReservation reservation = { RecordReservation, &required };
    assert(GenerateIndexedVertexData(reference, expected_indices, &skeleton, &context, world, tint,
                                     inherit ? &expected_draws : 0, 0, 0, 0));
    assert(GenerateIndexedVertexData(actual, indices, &skeleton, &context, world, tint,
                                     inherit ? &draws : 0, 0, 0, &reservation, &quads));
    assert(required == first_reservation);
    assert(!context.m_Clipper.isClipping());
    assert(actual.Size() && actual.Size() == reference.Size());
    for (uint32_t i = 0; i < actual.Size(); ++i)
    {
        const SpineVertex& a = actual[i];
        const SpineVertex& b = reference[i];
        assert(Near(a.x, b.x) && Near(a.y, b.y) && Near(a.z, b.z));
        assert(memcmp(&a.u, &b.u, sizeof(a) - offsetof(SpineVertex, u)) == 0);
    }
    assert(indices.Size() == expected_indices.Size());
    assert(memcmp(indices.Begin(), expected_indices.Begin(), indices.Size() * sizeof(uint32_t)) == 0);
    assert(draws.Size() == expected_draws.Size());
    if (inherit)
        assert(memcmp(draws.Begin(), expected_draws.Begin(), draws.Size() * sizeof(SpineIndexedDrawDesc)) == 0);
}

static void TestRegionRuns()
{
    GeometryFixture f;
    RegionQuads quads;
    f.m_Region.setU(0.17f);
    f.m_Region.setV(0.23f);
    RegionAttachment* first = f.AddRegion("first", -2);
    first->setRotation(37);
    first->setHeight(3);
    first->updateSequence();
    AddRegionQuad(quads, first);
    AddRegionQuad(quads, f.AddRegion("second", 0));
    AddRegionQuad(quads, f.AddRegion("third", 2));
    f.m_Data.getSlots()[2]->setBlendMode(BlendMode_Additive);
    RegionAttachment* sequence = f.AddRegion("sequence", 4, 2);
    sequence->getSequence().getUVs(1)[0] = 0.75f;
    AddRegionQuad(quads, sequence);
    AddRegionQuad(quads, f.AddMesh("mesh", 5));
    AddRegionQuad(quads, f.AddRegion("last", 6));
    assert(quads.Size() == 4);

    Skeleton skeleton(f.m_Data);
    skeleton.getBones()[0]->getPose().setRotation(26);
    skeleton.setScale(-0.75f, 1.25f);
    skeleton.getColor().set(0.5f, 1, 0.9f, 0.5f);
    SlotPose& pose = skeleton.getSlots()[1]->getPose();
    pose.setHasDarkColor(true);
    pose.getDarkColor().set(0.1f, 0.3f, 0.7f, 1);
    pose.getColor().set(0.2f, 1, 0.4f, 1);
    first->getColor().set(1, 0.3f, 1, 0.8f);
    skeleton.getSlots()[3]->getPose().setSequenceIndex(1);
    skeleton.updateWorldTransform(Physics_None);
    CheckRegionRuns(skeleton, quads, 8, true);
    CheckRegionRuns(skeleton, quads, 12, false);

    // Neither visibility nor the slot-to-attachment mapping is immutable.
    pose.getColor().a = 0;
    CheckRegionRuns(skeleton, quads, 4, false);
    pose.getColor().a = 1;
    pose.setAttachment(first);
    spine::Array<Slot*>& order = skeleton.getDrawOrder().getAppliedPose();
    Slot* tmp = order[0];
    order[0] = order[5];
    order[5] = tmp;
    CheckRegionRuns(skeleton, quads, 12, false);
    first->getColor().a = 0;
    CheckRegionRuns(skeleton, quads, 4, true);
}

static void TestClippedRegion()
{
    ClippedGeometryFixture f;
    RegionQuads quads;
    AddRegionQuad(quads, f.m_Quad);
    AddRegionQuad(quads, f.AddRegion("after", 10));
    Skeleton skeleton(f.m_Data);
    // The prepared outside quad must disappear under the mask. Only the
    // following region can use the dedicated writer.
    ClippingAttachment* mask = static_cast<ClippingAttachment*>(skeleton.getSlots()[0]->getPose().getAttachment());
    mask->setEndSlot(f.m_Outside);
    skeleton.updateWorldTransform(Physics_None);
    CheckRegionRuns(skeleton, quads, 4, true);
}

// Exercise every light and dark byte, including the signed JNA boundary.
// A non-identity tint can also take a light channel outside the unit interval.
static void TestColorPacking()
{
    GeometryFixture f;
    f.AddMesh("triangle", 0);
    Skeleton skeleton(f.m_Data);
    skeleton.updateWorldTransform(Physics_None);
    SlotPose& pose = skeleton.getSlots()[0]->getPose();
    pose.setHasDarkColor(true);
    dmArray<SpineVertex> vertices;
    for (unsigned i = 0; i < 256; ++i)
    {
        float t = i / 255.0f;
        pose.getColor().set(t, 1.0f - t, 1, 1);
        pose.getDarkColor().set(1.0f - t, t, 0.5f, 1);
        vertices.SetSize(0);
        GenerateVertexData(vertices, &skeleton, &f.m_Context, dmVMath::Matrix4::identity(), dmVMath::Vector4(1, 1, -1, 2));
        assert(vertices.Size() == 3);
        for (const SpineVertex* v = vertices.Begin(); v != vertices.End(); ++v)
        {
            assert(v->color.r == i && v->color.g == 255 - i && v->color.b == 0 && v->color.a == 255);
            assert(v->darkcolor.r == 255 - i && v->darkcolor.g == i && v->darkcolor.b == 128 && v->darkcolor.a == 255);
        }
    }
}

int main()
{
    Bone::setYDown(false);
    TestVertexReservation();
    TestVertexWriters();
    TestRegionRuns();
    TestClippedRegion();
    TestColorPacking();
    return 0;
}
