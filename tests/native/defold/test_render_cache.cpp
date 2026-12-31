// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#include <assert.h>
#include <initializer_list>

#include <common/vertices.h>
#include "../geometry_fixture.h"

// Observe actual sizing scans without adding counters to production builds.
static uint32_t s_CountQueries;
static const dmArray<dmSpine::SpineVertex>* s_CountBuffer;
static uint32_t s_ExpectedCapacity;

static uint32_t TrackVertexCount(spine::Skeleton* skeleton)
{
    // Resizing before the batch scan would copy the old allocation twice.
    if (s_CountBuffer)
        assert(s_CountBuffer->Capacity() == s_ExpectedCapacity);
    ++s_CountQueries;
    return dmSpine::CountUnclippedVertices(skeleton);
}

#define CountUnclippedVertices TrackVertexCount
#include "comp_spine_model.cpp"
#undef CountUnclippedVertices

using namespace dmSpine;

// Scene setup installs the animation listener, but these poses have no tracks
// or Lua state. Keep the script bindings out of the headless test executable.
namespace dmSpine
{
    void RunTrackCallback(dmScript::LuaCallbackInfo*, const dmDDF::Descriptor*, const char*, const dmMessage::URL*)
    {
        assert(false && "Unexpected animation callback");
    }

}

// The null adapter ships these test helpers in libgraphics_null, outside
// the public SDK headers. Read the buffers that the render object references.
extern "C" void GraphicsAdapterNull();
namespace dmGraphics
{
    uint32_t GetVertexBufferSize(HVertexBuffer buffer);
    uint32_t GetIndexBufferSize(HIndexBuffer buffer);
    void*    MapVertexBuffer(HContext context, HVertexBuffer buffer, BufferAccess access);
    void*    MapIndexBuffer(HContext context, HIndexBuffer buffer, BufferAccess access);
    bool     UnmapVertexBuffer(HContext context, HVertexBuffer buffer);
    bool     UnmapIndexBuffer(HContext context, HIndexBuffer buffer);
}

struct TestScene
{
    GeometryFixture           m_Fixture;
    spine::AnimationStateData m_Animations;
    SpineSceneData            m_Data;
    SpineSceneResource        m_Resource;

    TestScene(dmGameSystem::TextureSetResource* texture_set, float first_x)
    : m_Animations(m_Fixture.m_Data)
    {
        m_Fixture.AddMesh("first", first_x);
        m_Fixture.AddMesh("second", 12);
        m_Data.m_Skeleton = &m_Fixture.m_Data;
        m_Data.m_AnimationStateData = &m_Animations;
        m_Data.m_TextureSet = texture_set;
        m_Data.m_SlotNameToIndex.SetCapacity(2, 1);
        m_Data.m_SlotNameToIndex.Put(dmHashString64("first"), 0);
        m_Resource.m_Data = &m_Data;
    }

};

template <typename T>
static void CheckBlock(spine::Array<T*>& objects)
{
    assert(objects.size());
    uintptr_t base = (uintptr_t)objects[0];
    assert(base % alignof(T) == 0);
    for (size_t i = 1; i < objects.size(); ++i)
        assert((uintptr_t)objects[i] == base + i * sizeof(T));
}

static void CheckStorage(spine::Skeleton& skeleton, SkeletonStorage* storage)
{
    assert(storage);
    CheckBlock(skeleton.getBones());
    CheckBlock(skeleton.getSlots());
}

// Cover both sides of the break-even point, including an empty slot block.
static void TestSmallSkeletonStorage()
{
    const struct
    {
        size_t m_Bones;
        size_t m_Slots;
        bool   m_Pool;
    } cases[] = {
        {1, 0, false}, {1, 1, false}, {1, 2, false}, {1, 3, true},
        {2, 0, false}, {2, 1, false}, {2, 2, true},  {3, 0, true}
    };
    const char* names[] = {"first", "second", "third"};
    for (size_t i = 0; i < DM_ARRAY_SIZE(cases); ++i)
    {
        GeometryFixture fixture;
        for (size_t b = 1; b < cases[i].m_Bones; ++b)
        {
            fixture.m_Data.getBones().add(new spine::BoneData((int)b, names[b], fixture.m_Data.getBones()[0]));
        }
        for (size_t s = 0; s < cases[i].m_Slots; ++s)
        {
            fixture.AddMesh(names[s], 8);
        }

        SpineSceneInstance instance;
        instance.m_SkeletonInstance = NewModelSkeleton(fixture.m_Data, instance.m_SkeletonStorage);
        assert(instance.m_SkeletonInstance->getBones().size() == cases[i].m_Bones);
        assert(instance.m_SkeletonInstance->getSlots().size() == cases[i].m_Slots);
        assert((instance.m_SkeletonStorage != 0) == cases[i].m_Pool);
        instance.m_SkeletonInstance->updateWorldTransform(spine::Physics_Update);
        instance.ReleaseInstance();
    }
}

// Check the pooled layout, ordinary allocator and missing allocation tags.
static void TestSkeletonStorage()
{
    // At 280 bytes per bone, Tank fits below 32 KiB. Rounding each bone
    // up to 16 bytes would push the same 115 bones past that boundary.
    DefoldAtlasAttachmentLoader loader;
    const char* path = "assets/tank-pro/tank-pro.spinejson";
    int size;
    char* bytes = spine::SpineExtension::readFile(path, &size);
    assert(bytes && size > 0);
    spine::SkeletonData* data = ReadSkeletonData(&loader, path, bytes, size, false);
    spine::SpineExtension::free(bytes, __FILE__, __LINE__);
    assert(data && data->getBones().size() == 115 && data->getSlots().size() == 200);
    SkeletonStorage* storage = 0;
    spine::Skeleton* model = NewModelSkeleton(*data, storage);
    CheckStorage(*model, storage);
    DeleteSkeleton(model, storage);

    // A runtime with a different allocator won't call the packing hook.
    spine::SpineExtension* previous = spine::SpineExtension::getInstance();
    spine::DefaultSpineExtension fallback;
    spine::SpineExtension::setInstance(&fallback);
    model = NewModelSkeleton(*data, storage);
    assert(!storage);
    model->updateWorldTransform(spine::Physics_Update);
    DeleteSkeleton(model, storage);
    // Simulate a runtime that omits one allocation tag. The remaining
    // allocations can still look valid by size, but are out of sequence.
    struct MissingTag : spine::DefaultSpineExtension
    {
        spine::SpineExtension* m_Delegate;
        bool m_Skipped;

        void* _calloc(size_t size, const char* file, int line) override
        {
            if (!m_Skipped && size == sizeof(spine::Bone) && file && strstr(file, "Skeleton.cpp"))
            {
                m_Skipped = true;
                file = 0;
            }
            return m_Delegate->_calloc(size, file, line);
        }

        void _free(void* ptr, const char* file, int line) override
        {
            m_Delegate->_free(ptr, file, line);
        }
    } missing;
    missing.m_Delegate = previous;
    missing.m_Skipped = false;
    spine::SpineExtension::setInstance(&missing);
    model = NewModelSkeleton(*data, storage);
    assert(missing.m_Skipped && !storage);
    model->updateWorldTransform(spine::Physics_Update);
    DeleteSkeleton(model, storage);
    spine::SpineExtension::setInstance(previous);
    delete data;
}

// A scene switch inside a Spine event must keep the original skeleton and
// both packed arrays alive until AnimationState::apply finishes.
static void TestSkeletonLifetime()
{
    TestScene scene(0, 8);
    spine::SkeletonData& data = scene.m_Fixture.m_Data;
    data.getBones().add(new spine::BoneData(1, "child", data.getBones()[0]));
    dmGameSystemDDF::SpineModelDesc desc = {};
    SpineModelResource resource = {};
    resource.m_Ddf = &desc;
    resource.m_SpineScene = &scene.m_Resource;
    SpineModelWorld world = {};
    SpineModelComponent model = {};
    model.m_Resource = &resource;
    assert(SetupComponentFromScene(&world, &model, &scene.m_Resource, false, false));
    spine::Skeleton* original = model.m_SkeletonInstance;
    CheckStorage(*original, model.m_SkeletonStorage);
    assert(original->getBones()[0]->getChildren()[0] == original->getBones()[1]);

    // GUI skeletons and resizable slot data still use ordinary allocations.
    SpineSceneInstance gui;
    gui.m_SkeletonInstance = new spine::Skeleton(data);
    assert(!gui.m_SkeletonStorage);
    gui.ReleaseInstance();
    spine::Array<float>& deform = original->getSlots()[0]->getPose().getDeform();
    deform.setSize(sizeof(spine::Slot) / sizeof(float), 1);
    deform.setSize(512, 2);

    struct Context
    {
        SpineModelWorld*     m_World;
        SpineModelComponent* m_Model;
        bool                 m_Replaced;
    } context = {&world, &model, false};

    spine::Animation clip("once");
    clip.setDuration(0.5f);
    model.m_AnimationStateInstance->setListener([](spine::AnimationState*, spine::EventType type,
        spine::TrackEntry*, spine::Event*, void* user_data) {
        if (type != spine::EventType_Complete)
            return;
        Context* ctx = (Context*)user_data;
        SpineModelComponent* model = ctx->m_Model;
        SpineSceneInstance* pending = model->m_DeferredRelease;
        assert(pending);
        model->ReleaseInstance();
        assert(!model->m_SkeletonStorage && pending->m_SkeletonStorage);
        assert(SetupComponentFromScene(ctx->m_World, model, model->m_Resource->m_SpineScene, false, false));
        assert(pending->m_SkeletonStorage != model->m_SkeletonStorage);
        assert(pending->m_SkeletonInstance->getSlots()[0]->getPose().getDeform()[511] == 2);
        assert(pending->m_SkeletonInstance->getBones()[1] != model->m_SkeletonInstance->getBones()[1]);
        ctx->m_Replaced = true;
    }, &context);
    model.m_AnimationStateInstance->setAnimation(0, clip, false);
    model.m_AnimationStateInstance->update(0.75f);
    model.ApplyAnimationState(model.m_AnimationTracks);
    assert(context.m_Replaced && scene.m_Data.m_RefCount == 2);
    UpdateWorldTransformAndBounds(&world, model, 0, true);
    assert(model.m_Bounds.maxX == 12);
    model.ReleaseInstance();
    assert(scene.m_Data.m_RefCount == 1);
}

static bool BoundsContainX(SpineModelWorld& world, float x)
{
    const SpineModelBounds& bounds = GetRenderBounds(&world, *world.m_Components.GetRawObjects()[0]);
    return bounds.minX <= x && x <= bounds.maxX;
}

// Removing a model between update and render moves the last model into its
// slot. Neither its culling box nor its offset into the shared mesh may move.
static void TestBoundsAfterRemoval()
{
    TestScene scene(0, 33);
    dmGameSystemDDF::SpineModelDesc desc = {};
    SpineModelResource resource = {};
    resource.m_Ddf = &desc;
    resource.m_SpineScene = &scene.m_Resource;
    SpineModelWorld world = {};
    world.m_Components.SetCapacity(2);
    world.m_FrameId = UINT32_MAX;
    SpineModelComponent models[2] = {};
    uint32_t ids[2];
    for (uint32_t i = 0; i < 2; ++i)
    {
        SpineModelComponent& model = models[i];
        model.m_World = dmVMath::Matrix4::identity();
        model.m_Resource = &resource;
        ids[i] = world.m_Components.Alloc();
        SpineModelComponent* stored = &model;
        world.m_Components.Set(ids[i], stored);
        assert(SetupComponentFromScene(&world, &model, resource.m_SpineScene, false, false));
        model.m_SkeletonInstance->setX(i ? 0 : 80);
        model.m_Geometry.BeginDraw(world.m_FrameId);
        UpdateWorldTransformAndBounds(&world, model, 0, true);
    }

    // A later callback reassigns the current attachment. Culling must use
    // the original slice without appending another copy to the shared cache.
    const dmhash_t first = dmHashString64("first");
    const char* attachment = "first";
    scene.m_Data.m_AttachmentHashToName.SetCapacity(2, 1);
    scene.m_Data.m_AttachmentHashToName.Put(first, attachment);
    assert(CompSpineModelSetAttachment(&models[1], first, first));
    assert(models[1].m_Geometry.m_BoundsValid && !models[1].m_Geometry.m_Invalidated);
    assert(!BoundsContainX(world, 25));
    models[0].ReleaseInstance();
    world.m_Components.Free(ids[0], true);
    BeginFrame(&world);
    assert(world.m_FrameId == 1 && BoundsContainX(world, 25));
    assert(world.m_FrameMeshVertices.Size() == 24);
    // The persistent item keeps its logical ID after pool compaction.
    dmRender::RenderListEntry entries[2] = {};
    entries[0].m_UserData = entries[1].m_UserData = ids[1];
    uint32_t order[] = {0, 1};
    VertexBatch batch = { &world, entries, order, order, order + 2, 0, 0, false, false };
    assert(EstimateBatchVertices(&batch, 3) == 12);
    assert(models[1].m_Geometry.m_MeshFloatStart == 12);
    assert(models[1].m_Geometry.Positions(world.m_FrameMeshVertices)[0] == 33);

    // A later callback can remove the outermost mesh before the first draw.
    assert(CompSpineModelSetAttachment(&models[1], first, 0));
    assert(!models[1].m_Geometry.Positions(world.m_FrameMeshVertices));
    assert(!BoundsContainX(world, 25) && BoundsContainX(world, 8));
    assert(models[1].m_Geometry.m_MeshFloatCount == 6);
    assert(models[1].m_Geometry.Positions(world.m_FrameMeshVertices)[0] == 12);
    models[1].m_Geometry.BeginDraw(world.m_FrameId);
    assert(CompSpineModelSetAttachment(&models[1], first, 0));
    assert(models[1].m_Geometry.IsRepeat(world.m_FrameId));
    assert(models[1].m_Geometry.m_BoundsValid && models[1].m_Geometry.m_MeshFloatCount == 6);
    models[1].ReleaseInstance();
    world.m_Components.Free(ids[1], true);
    assert(scene.m_Data.m_RefCount == 1);

    // The engine can run another update before rendering, even after the
    // last model is gone. The late-update entry point owns the reset.
    dmGameObject::UpdateContext update;
    dmGameObject::ComponentsUpdateParams params = {};
    params.m_World = &world;
    params.m_UpdateContext = &update;
    dmGameObject::ComponentsUpdateResult result = {};
    assert(CompSpineModelLateUpdate(params, result) == dmGameObject::UPDATE_RESULT_OK);
    assert(!world.m_FrameMeshVertices.Size());
}

// Hiding and showing the region changes the emitted vertices. The adjacent
// mesh still occupies exactly the same slice of the position cache.
static void TestRegionVisibility()
{
    ClippedGeometryFixture fixture;
    spine::Skeleton skeleton(fixture.m_Data);
    SpineSceneData scene;
    const dmhash_t outside = dmHashString64("outside");
    scene.m_SlotNameToIndex.SetCapacity(2, 1);
    scene.m_SlotNameToIndex.Put(outside, fixture.m_Outside->getIndex());
    SpineModelComponent model = {};
    model.m_SceneData = &scene;
    model.m_SkeletonInstance = &skeleton;
    SpineModelWorld world = {};
    world.m_FrameId = 1;
    model.m_Geometry.BeginDraw(world.m_FrameId);
    UpdateWorldTransformAndBounds(&world, model, 0, BeginModelUpdate(&world));
    float* positions = model.m_Geometry.Positions(world.m_FrameMeshVertices);
    assert(positions && model.m_Geometry.m_MeshFloatCount == 6);
    for (float alpha : {0.0f, 1.0f})
    {
        model.m_Geometry.BeginDraw(world.m_FrameId);
        dmVMath::Vector4 tint(1, 1, 1, alpha);
        assert(CompSpineModelSetSlotColor(&model, outside, &tint));
        assert(model.m_Geometry.m_Invalidated && model.m_Geometry.m_BoundsValid);
        assert(positions == model.m_Geometry.Positions(world.m_FrameMeshVertices));
        dmArray<SpineVertex> vertices;
        dmArray<uint32_t> indices;
        assert(GenerateIndexedVertexData(vertices, indices, &skeleton, &world.m_GeometryContext,
                                         dmVMath::Matrix4::identity(), dmVMath::Vector4(1), 0,
                                         positions, model.m_Geometry.m_MeshFloatCount, 0));
        assert(vertices.Size() == (alpha == 0 ? 4u : 8u));
        assert(indices.Size() == (alpha == 0 ? 6u : 12u));
    }
}

template <typename T>
static void AssertSameBuffer(const dmArray<T>& a, const dmArray<T>& b)
{
    assert(a.Size() && a.Size() == b.Size());
    assert(memcmp(a.Begin(), b.Begin(), a.Size() * sizeof(T)) == 0);
}

// Compare the benchmark rig against an ordinary SDK skeleton and an
// independent, uncached draw, including constraints and the second track.
static void TestAnimatedGeometry()
{
    DefoldAtlasAttachmentLoader loader;
    spine::SkeletonBinary binary(loader);
    spine::SkeletonData* data = binary.readSkeletonDataFile("assets/spineboy/spineboy-pro.skel");
    assert(data);
    for (const char* clip : {"walk", "jump"})
    {
        spine::Skeleton reference(*data);
        SpineModelComponent model = {};
        model.m_SkeletonInstance = NewModelSkeleton(*data, model.m_SkeletonStorage);
        CheckStorage(*model.m_SkeletonInstance, model.m_SkeletonStorage);
        spine::AnimationStateData animations(*data);
        spine::AnimationState control(animations), packed(animations);
        for (spine::AnimationState* state : {&control, &packed})
        {
            state->setAnimation(0, clip, true);
            if (!strcmp(clip, "walk"))
                state->setAnimation(1, "aim", true);
        }

        SpineModelWorld world = {};
        GeometryContext context;
        const float dt = 1.0f / 60.0f;
        for (int frame = 0; frame < 60; ++frame)
        {
            control.update(dt);
            control.apply(reference);
            reference.update(dt);
            reference.updateWorldTransform(spine::Physics_Update);
            SpineModelBounds bounds;
            GetSkeletonBounds(&reference, bounds, context.m_Positions, 0);

            const bool update_bounds = BeginModelUpdate(&world);
            assert(update_bounds);
            packed.update(dt);
            packed.apply(*model.m_SkeletonInstance);
            UpdateWorldTransformAndBounds(&world, model, dt, update_bounds);
            assert(memcmp(&model.m_Bounds, &bounds, sizeof(bounds)) == 0);
            BeginFrame(&world);
            model.m_Geometry.BeginDraw(world.m_FrameId);
            assert((model.m_Geometry.m_MeshFloatCount != 0) == (frame != 0));
            dmArray<SpineVertex> reference_vertices;
            dmArray<SpineVertex> vertices;
            dmArray<uint32_t> indices[2];
            dmArray<SpineIndexedDrawDesc> draws[2];
            const dmVMath::Matrix4 identity = dmVMath::Matrix4::identity();
            const dmVMath::Vector4 white(1.0f);
            assert(GenerateIndexedVertexData(reference_vertices, indices[0], &reference, &context, identity, white, &draws[0], 0, 0, 0));
            assert(GenerateIndexedVertexData(vertices, indices[1], model.m_SkeletonInstance, &world.m_GeometryContext,
                identity, white, &draws[1], model.m_Geometry.Positions(world.m_FrameMeshVertices),
                model.m_Geometry.m_MeshFloatCount, 0));
            AssertSameBuffer(vertices, reference_vertices);
            assert(vertices.Size() == CountUnclippedVertices(model.m_SkeletonInstance));
            AssertSameBuffer(indices[0], indices[1]);
            AssertSameBuffer(draws[0], draws[1]);
        }
        model.ReleaseInstance();
    }
    delete data;
}

enum DrawSource
{
    UPLOAD,
    REUSE
};

static void Dispatch(SpineModelWorld& world, dmRender::RenderListEntry* entries, uint32_t* visible, uint32_t count)
{
    dmRender::RenderListDispatchParams params = {};
    params.m_UserData = &world;
    params.m_Buf = entries;
    params.m_Begin = visible;
    params.m_End = visible + count;
    for (auto op : {dmRender::RENDER_LIST_OPERATION_BEGIN, dmRender::RENDER_LIST_OPERATION_BATCH, dmRender::RENDER_LIST_OPERATION_END})
    {
        params.m_Operation = op;
        RenderListDispatch(params);
    }
}

// Only the first model is a known repeat. The other 999 have been drawn
// this frame, but the second view still needs to generate their vertices.
static void TestPartialReuse(SpineModelWorld& world, dmRender::RenderListEntry* entries)
{
    const uint32_t count = 1000;
    uint32_t visible[count];
    for (uint32_t i = 0; i < count; ++i)
    {
        visible[i] = i;
    }

    BeginFrame(&world);
    Dispatch(world, entries, visible, 1);
    Dispatch(world, entries, visible, 1);
    BeginFrame(&world);
    Dispatch(world, entries, visible, count);
    s_CountQueries = 0;
    Dispatch(world, entries, visible, count);
    assert(world.m_PendingCacheHits.Size() == 1 && s_CountQueries == count - 1);
    const SpinePassGeometry& pass = *CurrentPass(&world);
    assert(pass.m_Vertices.Capacity() == 6993 + 6993 / 16);
    assert(pass.m_Vertices.Size() == 7000 && pass.m_Indices.Size() == 9000);
    assert(pass.m_Indices[0] == 6993 && pass.m_Indices[9] == 0);

    // All entries are resident now. No sizing scan or upload is needed.
    uint32_t serial = world.m_UploadSerial;
    s_CountQueries = 0;
    Dispatch(world, entries, visible, count);
    assert(world.m_PendingCacheHits.Size() == count && !s_CountQueries && world.m_UploadSerial == serial);

    // Entries from alpha draws lack inherited blend descriptors. Regenerate
    // even if the previous draw still has the right vertex data.
    SpineModelComponent* first = world.m_Components.GetRawObjects()[0];
    first->m_Resource->m_Ddf->m_BlendMode = dmGameSystemDDF::SpineModelDesc::BLEND_MODE_INHERIT;
    Dispatch(world, entries, visible, count);
    assert(world.m_PendingCacheHits.Empty() && s_CountQueries == count);
    assert(CurrentPass(&world)->m_Vertices.Size() == 7000);
    first->m_Resource->m_Ddf->m_BlendMode = dmGameSystemDDF::SpineModelDesc::BLEND_MODE_ALPHA;
}

// Material changes can split a single dispatch into hundreds of batches.
// Bound the number of reallocations and the amount of data moved while cold.
static void TestFragmentedBatches(SpineModelWorld& world, dmRender::RenderListEntry* entries, uint32_t* visible, uint32_t count)
{
    for (uint32_t batch_size : {1u, 10u, 100u, count})
    {
        for (uint32_t frame = 0; frame < 2; ++frame)
        {
            BeginFrame(&world);
            dmRender::RenderListDispatchParams params = {};
            params.m_UserData = &world;
            params.m_Buf = entries;
            params.m_Operation = dmRender::RENDER_LIST_OPERATION_BEGIN;
            RenderListDispatch(params);
            SpinePassGeometry& pass = *CurrentPass(&world);
            if (!frame)
            {
                pass.m_Vertices.SetCapacity(0);
            }

            uint32_t copied = 0;
            uint32_t allocations = 0;
            s_CountQueries = 0;
            params.m_Operation = dmRender::RENDER_LIST_OPERATION_BATCH;
            for (uint32_t i = 0; i < count; i += batch_size)
            {
                const uint32_t capacity = pass.m_Vertices.Capacity();
                params.m_Begin = visible + i;
                params.m_End = params.m_Begin + batch_size;
                RenderListDispatch(params);
                if (pass.m_Vertices.Capacity() != capacity)
                {
                    ++allocations;
                    copied += capacity; // Upper bound on the number of vertices copied.
                }
            }
            params.m_Operation = dmRender::RENDER_LIST_OPERATION_END;
            RenderListDispatch(params);

            assert(pass.m_Vertices.Size() == 7 * count && pass.m_Indices.Size() == 9 * count);
            assert(world.m_RenderObjectsInUse == count / batch_size);
            assert(pass.m_Vertices.Capacity() < 2 * pass.m_Vertices.Size());
            assert(copied < 2 * pass.m_Vertices.Size());
            assert(allocations <= (frame ? 0u : 12u));
            if (count == world.m_Components.Size())
            {
                // The last growth should account for the remaining models.
                assert(pass.m_Vertices.Capacity() <= 7 * count + 7 * count / 8);
            }
            if (frame)
            {
                assert(!s_CountQueries);
            }
            if (batch_size == count)
            {
                assert(allocations == (frame ? 0u : 1u));
                assert(pass.m_Vertices.Capacity() == 7 * count + 7 * count / 16);
            }
        }
    }
}

// Exercise the same batches with a cold buffer and again with the retained allocation.
static void TestClippedBatches(SpineModelWorld& world, dmRender::RenderListEntry* entries, uint32_t* visible,
                               std::initializer_list<uint32_t> batch_ends, uint32_t vertices, uint32_t indices, uint32_t queries)
{
    uint32_t capacity = 0;
    for (uint32_t frame = 0; frame < 2; ++frame)
    {
        BeginFrame(&world);
        SpinePassGeometry& pass = *CurrentPass(&world);
        if (!frame)
        {
            pass.m_Vertices.SetCapacity(0);
        }
        dmRender::RenderListDispatchParams params = {};
        params.m_UserData = &world;
        params.m_Buf = entries;
        params.m_Operation = dmRender::RENDER_LIST_OPERATION_BEGIN;
        RenderListDispatch(params);
        params.m_Operation = dmRender::RENDER_LIST_OPERATION_BATCH;
        params.m_Begin = visible;
        s_CountQueries = 0;
        for (uint32_t end : batch_ends)
        {
            params.m_End = visible + end;
            RenderListDispatch(params);
            params.m_Begin = params.m_End;
        }
        params.m_Operation = dmRender::RENDER_LIST_OPERATION_END;
        RenderListDispatch(params);
        assert(pass.m_Vertices.Size() == vertices && pass.m_Indices.Size() == indices);
        assert(pass.m_Vertices.Capacity() <= vertices + vertices / 8);
        assert(s_CountQueries == (frame ? 0u : queries));
        assert(!frame || pass.m_Vertices.Capacity() == capacity);
        capacity = pass.m_Vertices.Capacity();
    }
}

// One batch needs 1,600 * 7 + 100 * 8 vertices. Counting only the known
// models used to reserve 11,900, then double to 23,800 for the final 100.
static void TestMixedClipping(dmGraphics::HContext graphics)
{
    ClippedGeometryFixture fixture;
    spine::AnimationStateData animations(fixture.m_Data);
    dmGameSystem::TextureResource texture = {};
    dmGameSystem::TextureSetResource textures = {};
    textures.m_Texture = &texture;
    SpineSceneData scene;
    scene.m_Skeleton = &fixture.m_Data;
    AddRegionQuad(scene.m_RegionQuads, fixture.m_Quad);
    scene.m_AnimationStateData = &animations;
    scene.m_TextureSet = &textures;
    SpineSceneResource scene_resource = {};
    scene_resource.m_Data = &scene;
    dmGameSystem::MaterialResource material = {};
    dmGameSystemDDF::SpineModelDesc desc = {};
    desc.m_BlendMode = dmGameSystemDDF::SpineModelDesc::BLEND_MODE_ALPHA;
    SpineModelResource resource = {};
    resource.m_Ddf = &desc;
    resource.m_Material = &material;
    resource.m_SpineScene = &scene_resource;

    const uint32_t count = 1700;
    SpineModelWorld world = {};
    world.m_Components.SetCapacity(count);
    world.m_RenderObjects.SetCapacity(1);
    world.m_VertexBuffer = dmGraphics::NewVertexBuffer(graphics, 0, 0, dmGraphics::BUFFER_USAGE_DYNAMIC_DRAW);
    world.m_IndexBuffer = dmGraphics::NewIndexBuffer(graphics, 0, 0, dmGraphics::BUFFER_USAGE_DYNAMIC_DRAW);
    SpineModelComponent* models = new SpineModelComponent[count]();
    dmRender::RenderListEntry entries[count] = {};
    dmArray<SpineVertex> expected[2];
    for (uint32_t i = 0; i < count; ++i)
    {
        SpineModelComponent& model = models[i];
        model.m_World = dmVMath::Matrix4::identity();
        model.m_Resource = &resource;
        assert(SetupComponentFromScene(&world, &model, &scene_resource, false, false));
        model.m_SkeletonInstance->getSlots()[0]->getPose().getColor().a = 0;
        model.m_SkeletonInstance->getBones()[1]->setActive(i >= 1600);
        UpdateWorldTransformAndBounds(&world, model, 0, true);
        entries[i].m_UserData = world.m_Components.Alloc();
        SpineModelComponent* component = &model;
        world.m_Components.Set(entries[i].m_UserData, component);
        if (i == 0 || i == 1600)
        {
            GenerateVertexData(expected[i >= 1600], model.m_SkeletonInstance, &fixture.m_Context,
                               model.m_World, dmVMath::Vector4(1.0f));
        }
    }
    assert(expected[0].Size() == 9 && expected[1].Size() == 12);

    world.m_Passes.SetCapacity(1);
    world.m_Passes.Push(new SpinePassGeometry());
    enum Order { LAST, FIRST, INTERLEAVED };
    for (Order order : {LAST, FIRST, INTERLEAVED})
    {
        uint32_t visible[count];
        uint32_t regular = 0, clipped = 1600;
        for (uint32_t i = 0; i < count; ++i)
        {
            bool mask = order == LAST ? i >= 1600 : (order == FIRST ? i < 100 : i % 17 == 0);
            visible[i] = mask ? clipped++ : regular++;
        }

        // Repeat with a partially filled allocation, then a warmed pass.
        for (uint32_t capacity : {0u, 7000u, 12000u})
        {
            BeginFrame(&world);
            dmArray<SpineVertex>& vertices = CurrentPass(&world)->m_Vertices;
            vertices.SetSize(0);
            vertices.SetCapacity(capacity);
            s_CountBuffer = &vertices;
            s_ExpectedCapacity = capacity;
            s_CountQueries = 0;
            Dispatch(world, entries, visible, count);
            s_CountBuffer = 0;
            const SpinePassGeometry& pass = *CurrentPass(&world);
            assert(pass.m_Vertices.Size() == 12000 && pass.m_Indices.Size() == 15600);
            assert(pass.m_Vertices.Capacity() <= 12000 + 12000 / 8);
            if (capacity == 0)
                assert(s_CountQueries == count);
            else if (capacity == 7000)
                assert(s_CountQueries > 0 && s_CountQueries < count / 2);
            else
                assert(!s_CountQueries && pass.m_Vertices.Capacity() == capacity);

            uint32_t index = 0;
            for (uint32_t id : visible)
            {
                const dmArray<SpineVertex>& reference = expected[id >= 1600];
                for (uint32_t j = 0; j < reference.Size(); ++j)
                {
                    uint32_t vertex = pass.m_Indices[index++];
                    assert(vertex < pass.m_Vertices.Size());
                    assert(memcmp(&pass.m_Vertices[vertex], &reference[j], sizeof(SpineVertex)) == 0);
                }
            }
            assert(index == pass.m_Indices.Size());
        }
    }
    uint32_t visible[count];
    world.m_FrameMeshVertices.BeginFrame();
    for (uint32_t i = 0; i < count; ++i)
    {
        visible[i] = i;
        models[i].m_SkeletonInstance->getBones()[1]->setActive(false);
        UpdateWorldTransformAndBounds(&world, models[i], 0, true);
    }
    TestFragmentedBatches(world, entries, visible, 1000);
    TestFragmentedBatches(world, entries, visible, count);

    // The first two batches fill 11,893 of 11,900 slots. The last clipped
    // model needs eight vertices, so the final slot crosses capacity by one.
    models[count - 1].m_SkeletonInstance->getBones()[1]->setActive(true);
    UpdateWorldTransformAndBounds(&world, models[count - 1], 0, true);
    TestClippedBatches(world, entries, visible, {1600, 1699, 1700}, 11901, 15303, 1601);
    TestPartialReuse(world, entries);

    // With no known sizes, clip every triangle. Starting empty, the writer
    // should double up to 8,192 slots and then reuse the buffer unchanged.
    world.m_FrameMeshVertices.BeginFrame();
    for (uint32_t i = 0; i < count; ++i)
    {
        models[i].m_SkeletonInstance->getBones()[1]->setActive(true);
        UpdateWorldTransformAndBounds(&world, models[i], 0, true);
    }
    for (uint32_t frame = 0; frame < 2; ++frame)
    {
        BeginFrame(&world);
        dmArray<SpineVertex>& vertices = CurrentPass(&world)->m_Vertices;
        if (!frame)
        {
            vertices.SetCapacity(0);
        }
        s_CountQueries = 0;
        Dispatch(world, entries, visible, 1000);
        assert(s_CountQueries == (frame ? 0u : 1000u));
        assert(vertices.Size() == 8000 && vertices.Capacity() == 8192);
        assert(CurrentPass(&world)->m_Indices.Size() == 12000);
    }

    // Only the first 100 models have known sizes. A final doubling near
    // the end of this batch would reserve 26,720 slots for 13,500 vertices.
    world.m_FrameMeshVertices.BeginFrame();
    for (uint32_t i = 0; i < count; ++i)
    {
        models[i].m_SkeletonInstance->getBones()[1]->setActive(i >= 100);
        UpdateWorldTransformAndBounds(&world, models[i], 0, true);
    }
    BeginFrame(&world);
    CurrentPass(&world)->m_Vertices.SetCapacity(0);
    s_CountQueries = 0;
    Dispatch(world, entries, visible, count);
    assert(s_CountQueries == count);
    assert(CurrentPass(&world)->m_Vertices.Size() == 13500);
    assert(CurrentPass(&world)->m_Vertices.Capacity() <= 13500 + 13500 / 8);

    // A quad followed by a single large clipped slot. Each triangle clips
    // to four vertices. The second batch must reserve that output only once.
    spine::Skeleton* first = models[0].m_SkeletonInstance;
    spine::Skeleton* second = models[1].m_SkeletonInstance;
    first->getSlots()[1]->getPose().setAttachment(0);
    second->getBones()[1]->setActive(true);
    second->getSlots()[2]->getPose().setAttachment(0);
    spine::MeshAttachment* mesh = static_cast<spine::MeshAttachment*>(second->getSlots()[1]->getPose().getAttachment());
    const uint32_t triangles = 4000;
    for (uint32_t i = 1; i < triangles; ++i)
    {
        mesh->getTriangles().add(0);
        mesh->getTriangles().add(1);
        mesh->getTriangles().add(2);
    }
    world.m_FrameMeshVertices.BeginFrame();
    UpdateWorldTransformAndBounds(&world, models[0], 0, true);
    UpdateWorldTransformAndBounds(&world, models[1], 0, true);
    TestClippedBatches(world, entries, visible, {1, 2}, 4 + 4 * triangles, 6 + 6 * triangles, 2);

    for (uint32_t i = 0; i < count; ++i)
        models[i].ReleaseInstance();
    delete[] models;
    for (uint32_t i = 0; i < world.m_Passes.Size(); ++i)
        delete world.m_Passes[i];
    dmGraphics::DeleteIndexBuffer(world.m_IndexBuffer);
    dmGraphics::DeleteVertexBuffer(world.m_VertexBuffer);
}

static void TestCacheFrameWrap(SpineModelWorld& world, dmRender::RenderListEntry* entries, uint32_t* visible)
{
    // Generate, cache, then reuse a model with inherited blend descriptors.
    world.m_FrameId = UINT32_MAX - 1;
    BeginFrame(&world);
    Dispatch(world, entries, visible, 1);
    Dispatch(world, entries, visible, 1);
    Dispatch(world, entries, visible, 1);
    assert(world.m_GeometryCache[entries[*visible].m_UserData].m_FrameId == UINT32_MAX);
    assert(world.m_PendingCacheHits.Size() == 1 && !world.m_FrameDrawDescData.Empty());

    BeginFrame(&world);
    assert(world.m_FrameId == 1 && world.m_GeometryCache.Empty() && world.m_FrameDrawDescData.Empty());
    Dispatch(world, entries, visible, 1);
    assert(world.m_PendingCacheHits.Empty() && CurrentPass(&world)->m_Vertices.Size() == 6);
    for (uint32_t i = 0; i < GEOMETRY_CACHE_IDLE_FRAMES; ++i)
    {
        BeginFrame(&world);
        Dispatch(world, entries, visible, 1);
    }
    assert(world.m_GeometryCache.Capacity() == 0);
    assert(world.m_PendingCacheHits.Capacity() == 0);
    assert(world.m_FrameDrawDescData.Capacity() == 0);
}

// Two visible models straddle the 16-bit boundary. A third, culled model
// must not contribute to the reservation or force a wider index type.
static void TestBatchBuffers(dmGraphics::HContext graphics)
{
    dmGameSystem::TextureResource texture = {};
    dmGameSystem::TextureSetResource texture_set = {};
    texture_set.m_Texture = &texture;
    TestScene large(&texture_set, 8), small(&texture_set, 8);
    dmGameSystem::MaterialResource material = {};
    dmGameSystemDDF::SpineModelDesc desc = {};
    SpineModelResource resource = {};
    resource.m_Ddf = &desc;
    resource.m_Material = &material;
    SpineModelWorld world = {};
    world.m_Components.SetCapacity(3);
    world.m_RenderObjects.SetCapacity(1);
    world.m_VertexBuffer = dmGraphics::NewVertexBuffer(graphics, 0, 0, dmGraphics::BUFFER_USAGE_DYNAMIC_DRAW);
    world.m_IndexBuffer = dmGraphics::NewIndexBuffer(graphics, 0, 0, dmGraphics::BUFFER_USAGE_DYNAMIC_DRAW);
    SpineModelComponent models[3] = {};
    dmRender::RenderListEntry entries[3] = {};
    for (uint32_t i = 0; i < 3; ++i)
    {
        SpineModelComponent* model = &models[i];
        model->m_Resource = &resource;
        model->m_World = dmVMath::Matrix4::identity();
        entries[i].m_UserData = world.m_Components.Alloc();
        world.m_Components.Set(entries[i].m_UserData, model);
        assert(SetupComponentFromScene(&world, model, i == 1 ? &small.m_Resource : &large.m_Resource, false, false));
    }

    uint32_t visible[] = {0, 1};
    spine::MeshAttachment* mesh = static_cast<spine::MeshAttachment*>(models[0].m_SkeletonInstance->getSlots()[0]->getPose().getAttachment());
    for (uint32_t count : {65537u, 65536u, 65537u})
    {
        // The three other meshes contribute three vertices each.
        uint32_t length = 2 * (count - 9);
        mesh->setWorldVerticesLength(length);
        mesh->getVertices().setSize(length, 0);
        mesh->getRegionUVs().setSize(length, 0);
        mesh->updateSequence();
        world.m_FrameMeshVertices.BeginFrame();
        for (SpineModelComponent& model : models)
            UpdateWorldTransformAndBounds(&world, model, 0, true);
        BeginFrame(&world);
        uint32_t scratch = world.m_Indices16.Capacity();
        Dispatch(world, entries, visible, 2);

        SpinePassGeometry& pass = *CurrentPass(&world);
        assert(pass.m_Vertices.Size() == count && pass.m_Vertices.Capacity() < count + count / 8);
        assert(pass.m_Indices.Size() == 12 && pass.m_Indices.Back() == count - 1);
        const bool narrow = count == 65536;
        const dmRender::RenderObject& ro = world.m_RenderObjects[0];
        assert(ro.m_IndexType == (narrow ? dmGraphics::TYPE_UNSIGNED_SHORT : dmGraphics::TYPE_UNSIGNED_INT));
        assert(dmGraphics::GetIndexBufferSize(ro.m_IndexBuffer) == 12 * (narrow ? 2 : 4));
        if (!narrow)
        {
            assert(world.m_Indices16.Capacity() == scratch);
            assert(GetIndexBufferData(&world) == pass.m_Indices.Begin());
        }
        const void* data = dmGraphics::MapIndexBuffer(graphics, ro.m_IndexBuffer, dmGraphics::BUFFER_ACCESS_READ_ONLY);
        for (uint32_t i = 0; i < 12; ++i)
        {
            uint32_t expected = i < 3 ? i : count - 12 + i;
            assert(pass.m_Indices[i] == expected);
            assert((narrow ? ((const uint16_t*)data)[i] : ((const uint32_t*)data)[i]) == expected);
        }
        dmGraphics::UnmapIndexBuffer(graphics, ro.m_IndexBuffer);
    }

    // Warm the cache, then draw only the last six vertices. Their original
    // indices need 32 bits, but the subset fits in a new 16-bit draw.
    Dispatch(world, entries, visible, 2);
    Dispatch(world, entries, visible + 1, 1);
    assert(world.m_PendingCacheHits.Size() == 1 && world.m_Is16BitIndex);
    assert(CurrentPass(&world)->m_Vertices.Size() == 6);
    assert(world.m_Indices16.Size() == 6);
    for (uint32_t i = 0; i < 6; ++i)
    {
        assert(world.m_Indices16[i] == i);
        assert(world.m_Passes[0]->m_Indices[6 + i] == 65531 + i);
    }

    // Simulate a cache hit filling the entire byte budget plus one fresh
    // model. Reject before copying or uploading and invalidate pending hits.
    uint32_t serial = world.m_UploadSerial;
    world.m_GeometryCache[0].m_VertexCount = UINT32_MAX / sizeof(SpineVertex);
    models[1].m_Geometry.Invalidate();
    Dispatch(world, entries, visible, 2);
    assert(world.m_UploadSerial == serial && world.m_GeometryCache.Empty());
    assert(world.m_RenderObjects[0].m_VertexCount == 0 && world.m_PendingCacheHits.Empty());
    assert(CurrentPass(&world)->m_Vertices.Empty() && CurrentPass(&world)->m_Indices.Empty());
    assert(dmGraphics::GetVertexBufferSize(world.m_VertexBuffer) == 6 * sizeof(SpineVertex));
    Dispatch(world, entries, visible, 2);
    ++serial;
    assert(world.m_UploadSerial == serial && world.m_RenderObjects[0].m_VertexCount == 12);

    // A later batch can exceed the index budget after submitting render
    // objects in both the primary array and a stable overflow block.
    dmRender::RenderListDispatchParams params = {};
    params.m_UserData = &world;
    params.m_Buf = entries;
    params.m_Begin = visible;
    params.m_End = visible + 1;
    params.m_Operation = dmRender::RENDER_LIST_OPERATION_BEGIN;
    RenderListDispatch(params);
    params.m_Operation = dmRender::RENDER_LIST_OPERATION_BATCH;
    RenderListDispatch(params);
    ++params.m_Begin;
    ++params.m_End;
    RenderListDispatch(params);
    assert(world.m_RenderObjectsInUse == 2 && world.m_RenderObjectOverflowBlocks.Size() == 1);
    world.m_GeometryCache[1].m_IndexCount = UINT32_MAX;
    RenderListDispatch(params);
    assert(world.m_BufferOverflow);
    params.m_Operation = dmRender::RENDER_LIST_OPERATION_END;
    RenderListDispatch(params);
    assert(world.m_UploadSerial == serial && world.m_GeometryCache.Empty());
    assert(!world.m_RenderObjects[0].m_VertexCount && !world.m_RenderObjectOverflowBlocks[0][0].m_VertexCount);
    Dispatch(world, entries, visible, 2);
    assert(!world.m_BufferOverflow && world.m_UploadSerial == serial + 1);
    assert(CurrentPass(&world)->m_Vertices.Size() == 65537 && CurrentPass(&world)->m_Indices.Size() == 12);

    // Reject a draw with cached blend descriptors, then use a single view.
    // No repeated draw will repopulate the invalidated cache before it expires.
    desc.m_BlendMode = dmGameSystemDDF::SpineModelDesc::BLEND_MODE_INHERIT;
    Dispatch(world, entries, visible, 2);
    Dispatch(world, entries, visible, 2);
    assert(world.m_PendingCacheHits.Size() == 2 && !world.m_FrameDrawDescData.Empty());
    world.m_GeometryCache[1].m_IndexCount = UINT32_MAX;
    Dispatch(world, entries, visible, 2);
    assert(world.m_BufferOverflow && world.m_GeometryCache.Empty());
    for (uint32_t i = 0; i <= GEOMETRY_CACHE_IDLE_FRAMES; ++i)
    {
        BeginFrame(&world);
        Dispatch(world, entries, visible + 1, 1);
        assert(!world.m_BufferOverflow && CurrentPass(&world)->m_Vertices.Size() == 6);
    }
    assert(world.m_GeometryCache.Capacity() == 0);
    assert(world.m_PendingCacheHits.Capacity() == 0);
    assert(world.m_FrameDrawDescData.Capacity() == 0);

    TestCacheFrameWrap(world, entries, visible + 1);

    for (SpineModelComponent& model : models)
        model.ReleaseInstance();
    for (uint32_t i = 0; i < world.m_Passes.Size(); ++i)
        delete world.m_Passes[i];
    dmGraphics::DeleteIndexBuffer(world.m_IndexBuffer);
    dmGraphics::DeleteVertexBuffer(world.m_VertexBuffer);
}

// Dispatch one visible model through the same three operations as render.draw.
// Inspect the uploads after END without submitting a material to a renderer.
static void Draw(dmGraphics::HContext graphics, SpineModelWorld& world, DrawSource source, uint32_t count, float first_x)
{
    uint32_t serial = world.m_UploadSerial;
    uint32_t index = 0;
    dmRender::RenderListEntry entry = {};
    entry.m_UserData = index;
    Dispatch(world, &entry, &index, 1);

    assert(world.m_RenderObjectsInUse == 1);
    const dmRender::RenderObject& ro = world.m_RenderObjects[0];
    assert(ro.m_VertexStart == 0 && ro.m_VertexCount == count);
    assert(ro.m_IndexType == dmGraphics::TYPE_UNSIGNED_SHORT);
    assert(dmGraphics::GetIndexBufferSize(ro.m_IndexBuffer) == count * sizeof(uint16_t));
    assert(dmGraphics::GetVertexBufferSize(ro.m_VertexBuffer) == count * sizeof(SpineVertex));
    const uint16_t* indices = (const uint16_t*)dmGraphics::MapIndexBuffer(graphics, ro.m_IndexBuffer, dmGraphics::BUFFER_ACCESS_READ_ONLY);
    const SpineVertex* vertices = (const SpineVertex*)dmGraphics::MapVertexBuffer(graphics, ro.m_VertexBuffer, dmGraphics::BUFFER_ACCESS_READ_ONLY);
    for (uint32_t i = 0; i < count; ++i)
    {
        assert(indices[i] == i);
    }

    assert(vertices[indices[0]].x == first_x);
    assert(vertices[indices[count - 3]].x == 12);
    dmGraphics::UnmapVertexBuffer(graphics, ro.m_VertexBuffer);
    dmGraphics::UnmapIndexBuffer(graphics, ro.m_IndexBuffer);

    // Identical vertices alone would also pass if every draw regenerated the mesh.
    assert(world.m_PendingCacheHits.Size() == (source == REUSE ? 1u : 0u));
    assert(world.m_UploadSerial == serial + (source == UPLOAD ? 1u : 0u));
}

enum Change
{
    REMOVE_ATTACHMENT,
    HIDE_SLOT,
    TINT_SLOT,
    REPLACE_SCENE
};

// Warm both the culling positions and the previous pass. A same-frame change
// must refresh packed vertices and only invalidate positions when necessary.
static void TestRenderCache(dmGraphics::HContext graphics, Change change)
{
    dmGameSystem::TextureResource texture = {};
    dmGameSystem::TextureSetResource texture_set = {};
    texture_set.m_Texture = &texture;
    TestScene original(&texture_set, 8);
    TestScene replacement(&texture_set, 33);
    dmGameSystem::MaterialResource material = {};
    dmGameSystemDDF::SpineModelDesc desc = {};
    desc.m_BlendMode = dmGameSystemDDF::SpineModelDesc::BLEND_MODE_INHERIT;
    SpineModelResource resource = {};
    resource.m_Ddf = &desc;
    resource.m_Material = &material;
    resource.m_SpineScene = &original.m_Resource;

    SpineModelWorld world = {};
    SpineModelComponent component = {};
    component.m_World = dmVMath::Matrix4::identity();
    component.m_Resource = &resource;
    SpineModelComponent* model = &component;
    world.m_Components.SetCapacity(1);
    world.m_Components.Set(world.m_Components.Alloc(), model);
    world.m_RenderObjects.SetCapacity(1);
    world.m_Passes.SetCapacity(1);
    world.m_Passes.Push(new SpinePassGeometry());
    world.m_VertexBuffer = dmGraphics::NewVertexBuffer(graphics, 0, 0, dmGraphics::BUFFER_USAGE_DYNAMIC_DRAW);
    world.m_IndexBuffer = dmGraphics::NewIndexBuffer(graphics, 0, 0, dmGraphics::BUFFER_USAGE_DYNAMIC_DRAW);
    assert(SetupComponentFromScene(&world, model, resource.m_SpineScene, false, false));

    UpdateWorldTransformAndBounds(&world, component, 0, BeginModelUpdate(&world));
    assert(component.m_Geometry.m_BoundsValid && component.m_Bounds.maxX == 12);
    assert(world.m_FrameMeshVertices.Size() == 0); // Never drawn.
    BeginFrame(&world);
    assert(BoundsContainX(world, 8) && !BoundsContainX(world, 25));
    Draw(graphics, world, UPLOAD, 6, 8);
    Draw(graphics, world, UPLOAD, 6, 8);

    // Consecutive updates still advance the pose, but no longer fill the mesh
    // cache until submission. The resumed draw must use the final pose.
    model->m_SkeletonInstance->setX(30);
    UpdateWorldTransformAndBounds(&world, component, 0, BeginModelUpdate(&world));
    assert(component.m_Bounds.maxX == 42 && world.m_FrameMeshVertices.Size() == 12);
    assert(!BoundsContainX(world, 8) && BoundsContainX(world, 35));
    const float start_time = model->m_SkeletonInstance->getTime();
    const uint32_t skipped = GEOMETRY_CACHE_IDLE_FRAMES + 1;
    for (uint32_t i = 0; i < skipped; ++i)
    {
        model->m_SkeletonInstance->setX((float)(skipped - i - 1));
        UpdateWorldTransformAndBounds(&world, component, 0.25f, BeginModelUpdate(&world));
        assert(!component.m_Geometry.m_BoundsValid && !component.m_Geometry.m_MeshFloatCount);
        assert(!world.m_FrameMeshVertices.Size());
    }
    assert(!world.m_FrameMeshVertices.Capacity());
    assert(model->m_SkeletonInstance->getTime() == start_time + skipped * 0.25f);
    BeginFrame(&world);
    assert(BoundsContainX(world, 8) && !BoundsContainX(world, 25));
    assert(world.m_FrameMeshVertices.Size() == 12);
    assert(model->m_Geometry.m_MeshFloatCount == 12);
    Draw(graphics, world, UPLOAD, 6, 8);
    Draw(graphics, world, REUSE, 6, 8);
    assert(!CurrentPass(&world)->m_Vertices.Capacity());
    assert(world.m_RenderObjects[0].m_DestinationBlendFactor == dmGraphics::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);

    // Rendering again without an update must keep the positions, but the
    // previous frame's upload cannot be used as a pass in this frame.
    BeginFrame(&world);
    assert(world.m_FrameMeshVertices.Size() == 12 && BoundsContainX(world, 8));
    Draw(graphics, world, UPLOAD, 6, 8);
    Draw(graphics, world, REUSE, 6, 8);

    if (change == TINT_SLOT)
    {
        // A later callback changes RGB and nonzero opacity without changing
        // the meshes. The next draw must upload the new color at the same XY.
        float* positions = component.m_Geometry.Positions(world.m_FrameMeshVertices);
        dmVMath::Vector4 tint(0.5f, 1, 1, 0.25f);
        assert(CompSpineModelSetSlotColor(model, dmHashString64("first"), &tint));
        assert(component.m_Geometry.m_BoundsValid && component.m_Geometry.m_Invalidated);
        assert(positions && positions == component.m_Geometry.Positions(world.m_FrameMeshVertices));
        assert(component.m_Geometry.m_MeshFloatCount == 12);
        Draw(graphics, world, UPLOAD, 6, 8);
        const SpineVertex* vertices = CurrentPass(&world)->m_Vertices.Begin();
        assert(vertices[0].color.r == 128 && vertices[0].color.a == 64);
        assert(vertices[3].color.r == 255 && vertices[3].color.a == 255);
        Draw(graphics, world, REUSE, 6, 8);
    }
    else if (change == REPLACE_SCENE)
    {
        // The sizes match, but both positions and inherited blend state change.
        replacement.m_Data.m_Skeleton->getSlots()[0]->setBlendMode(spine::BlendMode_Additive);
        replacement.m_Data.m_Skeleton->getSlots()[1]->setBlendMode(spine::BlendMode_Additive);
        model->ReleaseInstance();
        model->m_SpineScene = &replacement.m_Resource;
        assert(SetupComponentFromScene(&world, model, model->m_SpineScene, false, false));
        assert(!component.m_Geometry.m_BoundsValid && BoundsContainX(world, 25));
        assert(component.m_Bounds.maxX == 33 && component.m_Geometry.m_Invalidated);
        assert(world.m_FrameMeshVertices.Size() == 12 && !component.m_Geometry.m_MeshFloatCount);
        Draw(graphics, world, UPLOAD, 6, 33);
        assert(world.m_RenderObjects[0].m_DestinationBlendFactor == dmGraphics::BLEND_FACTOR_ONE);
        Draw(graphics, world, REUSE, 6, 33);
        assert(world.m_RenderObjects[0].m_DestinationBlendFactor == dmGraphics::BLEND_FACTOR_ONE);
    }
    else
    {
        const dmhash_t first = dmHashString64("first");
        if (change == REMOVE_ATTACHMENT)
        {
            assert(CompSpineModelSetAttachment(model, first, 0));
            assert(!component.m_Geometry.m_BoundsValid);
        }
        else
        {
            // Spine clamps negative alpha to zero. Transparent meshes still
            // contribute to bounds, but are absent from the position stream.
            dmVMath::Vector4 transparent(1, 1, 1, -1);
            assert(CompSpineModelSetSlotColor(model, first, &transparent));
            assert(component.m_Geometry.m_BoundsValid);
        }

        // The second mesh now occupies the first vertex range.
        assert(BoundsContainX(world, 8) && CountUnclippedVertices(model->m_SkeletonInstance) == 3);
        assert(component.m_Geometry.m_BoundsValid && !component.m_Geometry.m_MeshFloatCount);
        Draw(graphics, world, UPLOAD, 3, 12);
        Draw(graphics, world, REUSE, 3, 12);

        if (change == HIDE_SLOT)
        {
            // The hidden slot was omitted from the new pose's position stream.
            // Showing it again must not assign the other mesh's XY to it.
            UpdateWorldTransformAndBounds(&world, component, 0, BeginModelUpdate(&world));
            assert(component.m_Geometry.m_BoundsValid && component.m_Geometry.m_MeshFloatCount == 6);
            assert(component.m_Geometry.Positions(world.m_FrameMeshVertices)[0] == 12);
            dmVMath::Vector4 opaque(1.0f);
            assert(CompSpineModelSetSlotColor(model, first, &opaque));
            assert(component.m_Geometry.m_BoundsValid && !component.m_Geometry.m_MeshFloatCount);
            BeginFrame(&world);
        }
        else
        {
            // Restoring the default skin brings back both original meshes.
            assert(CompSpineModelSetSkin(model, 0, 0, 0));
        }
        Draw(graphics, world, UPLOAD, 6, 8);
        Draw(graphics, world, REUSE, 6, 8);
    }

    model->ReleaseInstance();
    assert(original.m_Data.m_RefCount == 1 && replacement.m_Data.m_RefCount == 1);
    for (uint32_t i = 0; i < world.m_Passes.Size(); ++i)
    {
        delete world.m_Passes[i];
    }

    dmGraphics::DeleteIndexBuffer(world.m_IndexBuffer);
    dmGraphics::DeleteVertexBuffer(world.m_VertexBuffer);
}

int main()
{
    spine::Bone::setYDown(false);
    TestSmallSkeletonStorage();
    TestSkeletonStorage();
    TestSkeletonLifetime();
    TestBoundsAfterRemoval();
    TestRegionVisibility();
    TestAnimatedGeometry();
    GraphicsAdapterNull();
    assert(dmGraphics::InstallAdapter(dmGraphics::ADAPTER_FAMILY_NULL) == dmGraphics::RESULT_OK);
    WindowCreateParams window_params;
    WindowCreateParamsInitialize(&window_params);
    window_params.m_Width = window_params.m_Height = 1;
    dmGraphics::ContextParams params;
    params.m_Window = WindowNew();
    assert(WindowOpen(params.m_Window, &window_params) == WINDOW_RESULT_OK);
    dmGraphics::HContext graphics = dmGraphics::NewContext(params);
    assert(graphics);

    TestBatchBuffers(graphics);
    TestMixedClipping(graphics);
    TestRenderCache(graphics, REMOVE_ATTACHMENT);
    TestRenderCache(graphics, HIDE_SLOT);
    TestRenderCache(graphics, TINT_SLOT);
    TestRenderCache(graphics, REPLACE_SCENE);

    dmGraphics::DeleteContext(graphics);
    WindowClose(params.m_Window);
    WindowDelete(params.m_Window);
    return 0;
}
