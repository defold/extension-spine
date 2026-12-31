// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#include <assert.h>
#include <math.h>
#include "../geometry_fixture.h"

namespace spine
{
    SpineExtension* getDefaultExtension()
    {
        return new DefaultSpineExtension();
    }
}

using namespace dmSpine;
using namespace spine;

static void CheckBounds(GeometryFixture& f, Skeleton& skeleton)
{
    float x, y, width, height;
    skeleton.getBounds(x, y, width, height);
    SpineModelBounds bounds;
    GetSkeletonBounds(&skeleton, bounds, f.m_Context.m_Positions, 0);
    // Allow platform differences in fused multiply-add rounding.
    assert(fabsf(bounds.minX - x) < 0.00001f && fabsf(bounds.minY - y) < 0.00001f);
    assert(fabsf(bounds.maxX - (x + width)) < 0.00001f && fabsf(bounds.maxY - (y + height)) < 0.00001f);
}

static void TestRegionBounds()
{
    GeometryFixture f;
    f.AddRegion("transparent", -7)->getColor().a = 0;
    RegionAttachment* region = f.AddRegion("sequence", 3, 2);
    region->setRotation(37);
    region->setHeight(6);
    region->updateSequence();
    // Simulate differently trimmed atlas frames.
    for (int i = 0; i < 8; i += 2)
        region->getSequence().getOffsets(1)[i] += 9;
    Skeleton skeleton(f.m_Data);
    skeleton.setScale(-1.25f, 0.5f);
    skeleton.setPosition(3, -2);
    skeleton.getBones()[0]->getPose().setRotation(23);
    skeleton.getBones()[0]->getPose().setShearY(17);
    skeleton.updateWorldTransform(Physics_None);
    CheckBounds(f, skeleton);
    skeleton.getSlots()[1]->getAppliedPose().setSequenceIndex(1);
    CheckBounds(f, skeleton);
    assert(f.m_Context.m_Positions.size() == 0);

    skeleton.getBones()[0]->setActive(false);
    SpineModelBounds bounds;
    GetSkeletonBounds(&skeleton, bounds, f.m_Context.m_Positions, 0);
    assert(bounds.minX > bounds.maxX && bounds.minY > bounds.maxY);
}

static void TestMixedBounds()
{
    GeometryFixture f;
    f.AddRegion("region", 5);
    MeshAttachment* mesh = f.AddMesh("mesh", -3);
    Skeleton skeleton(f.m_Data);
    skeleton.updateWorldTransform(Physics_None);
    // Cover a vector of four vertices followed by each possible tail length.
    for (int n = 4; n <= 7; ++n)
    {
        mesh->setWorldVerticesLength(n * 2);
        mesh->getVertices().add(-2.0f * n);
        mesh->getVertices().add(3.0f * n);
        CheckBounds(f, skeleton);
    }
}

// Inspect the exact slot data consumed by the model, editor and GUI writers.
struct Capture
{
    const float* m_Source[3];
    float        m_X[3];
    uint32_t     m_Count;

    bool Write(const SlotGeometry& geometry, Slot&, const Color&, const Color&)
    {
        assert(m_Count < 3 && geometry.m_VertexCount == 3 && geometry.m_IndexCount == 3);
        m_Source[m_Count] = geometry.m_Positions;
        m_X[m_Count++] = geometry.m_Positions[geometry.m_Indices[0] * 2];
        return true;
    }
};

static Capture Draw(GeometryFixture& f, Skeleton& skeleton, const ModelGeometry& geometry)
{
    Capture capture = {};
    GenerateGeometry(capture, skeleton, f.m_Context, geometry.Positions(f.m_Cache), geometry.m_MeshFloatCount);
    return capture;
}

// A scene replacement after culling can have exactly the same mesh sizes.
// Neither the positions from culling nor a previous pass may be reused.
static void TestReplacement()
{
    GeometryFixture f;
    f.AddMesh("mesh", 8);
    Skeleton first(f.m_Data), second(f.m_Data);
    first.updateWorldTransform(Physics_None);
    second.setX(25);
    second.updateWorldTransform(Physics_None);
    ModelGeometry model = {};
    SpineModelBounds bounds;
    GetModelBounds(&first, bounds, f.m_Context.m_Positions, f.m_Cache, model, UINT32_MAX);
    assert(!model.m_MeshFloatCount && CountUnclippedVertices(&first) == 3);
    assert(!model.BeginDraw(1));
    assert(Draw(f, first, model).m_X[0] == 8);

    f.m_Cache.BeginFrame();
    GetModelBounds(&first, bounds, f.m_Context.m_Positions, f.m_Cache, model, 1);
    assert(model.m_MeshFloatCount == 6);
    model.Invalidate();
    assert(!model.m_MeshFloatCount);
    assert(!model.BeginDraw(2));
    assert(Draw(f, second, model).m_X[0] == 33);
    assert(model.BeginDraw(2));
    model.Invalidate();
    assert(!model.BeginDraw(2));
    assert(Draw(f, first, model).m_X[0] == 8);
}

// Hidden slots and attachments affect bounds but consume no cached XY pairs.
// A change of visibility between culling and draw must not shift later meshes.
static void TestTransparentMeshes()
{
    GeometryFixture f;
    f.AddMesh("hidden slot", -20);
    f.AddMesh("visible", 8);
    f.AddMesh("hidden mesh", 42)->getColor().a = 0;
    f.AddMesh("last", 12);
    Skeleton skeleton(f.m_Data);
    skeleton.getSlots()[0]->getPose().getColor().a = 0;
    skeleton.updateWorldTransform(Physics_None);
    ModelGeometry model = {};
    model.BeginDraw(1);
    SpineModelBounds bounds;
    GetModelBounds(&skeleton, bounds, f.m_Context.m_Positions, f.m_Cache, model, 1);
    assert(bounds.minX == -20 && bounds.maxX == 42 && bounds.maxY == 4);
    assert(f.m_Cache.Size() == 12 && model.m_MeshFloatCount == 12);
    assert(CountUnclippedVertices(&skeleton) == 6);

    // Simulate later components growing the world buffer before dispatch.
    f.m_Cache.Append(1024);
    for (int pass = 0; pass < 2; ++pass)
    {
        Capture draw = Draw(f, skeleton, model);
        assert(draw.m_Count == 2 && draw.m_X[0] == 8 && draw.m_X[1] == 12);
        assert(draw.m_Source[0] == f.m_Cache.At(0) && draw.m_Source[1] == f.m_Cache.At(6));
    }

    skeleton.getSlots()[0]->getAppliedPose().getColor().a = 1;
    model.Invalidate();
    assert(CountUnclippedVertices(&skeleton) == 9);
    Capture draw = Draw(f, skeleton, model);
    assert(draw.m_Count == 3 && draw.m_X[0] == -20 && draw.m_X[1] == 8 && draw.m_X[2] == 12);
}

// A brief drop in demand must preserve capacity. A sustained drop should
// release the peak allocation even when a smaller group stays on screen.
static void TestCacheLifetime()
{
    GeometryFixture f;
    MeshAttachment* mesh = f.AddMesh("mesh", 5);
    Skeleton skeleton(f.m_Data);
    skeleton.updateWorldTransform(Physics_None);
    ModelGeometry model = {};
    model.BeginDraw(1);
    SpineModelBounds bounds;
    mesh->getColor().a = 0;
    GetModelBounds(&skeleton, bounds, f.m_Context.m_Positions, f.m_Cache, model, 1);
    assert(bounds.maxX == 5 && !f.m_Cache.Capacity() && Draw(f, skeleton, model).m_Count == 0);
    assert(CountUnclippedVertices(&skeleton) == 0);
    mesh->getColor().a = 1;
    f.m_Cache.Append(4096);
    size_t peak = f.m_Cache.Capacity();
    f.m_Cache.BeginFrame();
    for (uint32_t i = 0; i < GEOMETRY_CACHE_IDLE_FRAMES; ++i)
    {
        GetModelBounds(&skeleton, bounds, f.m_Context.m_Positions, f.m_Cache, model, 1);
        assert(f.m_Cache.Capacity() == peak && Draw(f, skeleton, model).m_X[0] == 5);
        f.m_Cache.BeginFrame();
    }

    assert(f.m_Cache.Capacity() >= 6 && f.m_Cache.Capacity() < peak);
    for (uint32_t i = 0; i < GEOMETRY_CACHE_IDLE_FRAMES; ++i)
    {
        assert(f.m_Cache.Capacity());
        f.m_Cache.BeginFrame();
    }

    assert(!f.m_Cache.Capacity());
    GetModelBounds(&skeleton, bounds, f.m_Context.m_Positions, f.m_Cache, model, 1);
    assert(Draw(f, skeleton, model).m_X[0] == 5);
}

// Aborting on a clipped slot must leave the shared clipper ready for the
// next model and stop before writing the quad that follows the mask.
static void TestRejectedGeometry()
{
    struct Reject
    {
        uint32_t m_Calls;

        bool Write(const SlotGeometry& geometry, Slot&, const Color&, const Color&)
        {
            assert(geometry.m_VertexCount == 4);
            ++m_Calls;
            return false;
        }
    } reject = {};
    ClippedGeometryFixture f;
    Skeleton skeleton(f.m_Data);
    skeleton.updateWorldTransform(Physics_None);
    assert(!GenerateGeometry(reject, skeleton, f.m_Context, 0, 0));
    assert(reject.m_Calls == 1 && !f.m_Context.m_Clipper.isClipping());
}

int main()
{
    Bone::setYDown(false);
    TestRegionBounds();
    TestMixedBounds();
    TestReplacement();
    TestTransparentMeshes();
    TestCacheLifetime();
    TestRejectedGeometry();
    return 0;
}
