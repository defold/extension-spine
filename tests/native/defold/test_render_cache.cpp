// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#include <assert.h>

// Exercise the private render dispatch and scene setup without exporting test hooks.
#include "comp_spine_model.cpp"
#include "../geometry_fixture.h"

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

enum DrawSource
{
    UPLOAD,
    REUSE
};

// Dispatch one visible model through the same three operations as render.draw.
// Inspect the uploads after END without submitting a material to a renderer.
static void Draw(dmGraphics::HContext graphics, SpineModelWorld& world, DrawSource source, uint32_t count, float first_x)
{
    uint32_t serial = world.m_UploadSerial;
    uint32_t index = 0;
    dmRender::RenderListEntry entry = {};
    entry.m_UserData = index;
    dmRender::RenderListDispatchParams params = {};
    params.m_UserData = &world;
    params.m_Buf = &entry;
    params.m_Begin = &index;
    params.m_End = &index + 1;
    params.m_Operation = dmRender::RENDER_LIST_OPERATION_BEGIN;
    RenderListDispatch(params);
    params.m_Operation = dmRender::RENDER_LIST_OPERATION_BATCH;
    RenderListDispatch(params);
    params.m_Operation = dmRender::RENDER_LIST_OPERATION_END;
    RenderListDispatch(params);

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
    REPLACE_SCENE
};

// Warm both the culling positions and the previous pass. A same-frame change
// must reject both, then the following draw must reuse the replacement.
static void TestRenderCache(dmGraphics::HContext graphics, Change change)
{
    dmGameSystem::TextureResource texture;
    dmGameSystem::TextureSetResource texture_set;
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

    BeginFrame(&world);
    Draw(graphics, world, UPLOAD, 6, 8);
    Draw(graphics, world, UPLOAD, 6, 8);

    BeginFrame(&world);
    SpineModelBounds bounds;
    GetModelBounds(model->m_SkeletonInstance, bounds, world.m_GeometryContext.m_Positions,
                   world.m_FrameMeshVertices, model->m_Geometry, GetPrevFrameId(&world));
    assert(model->m_Geometry.m_MeshFloatCount == 12);
    Draw(graphics, world, UPLOAD, 6, 8);
    Draw(graphics, world, REUSE, 6, 8);
    assert(world.m_RenderObjects[0].m_DestinationBlendFactor == dmGraphics::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);

    if (change == REPLACE_SCENE)
    {
        // The sizes match, but both positions and inherited blend state change.
        replacement.m_Data.m_Skeleton->getSlots()[0]->setBlendMode(spine::BlendMode_Additive);
        replacement.m_Data.m_Skeleton->getSlots()[1]->setBlendMode(spine::BlendMode_Additive);
        model->ReleaseInstance();
        model->m_SpineScene = &replacement.m_Resource;
        assert(SetupComponentFromScene(&world, model, model->m_SpineScene, false, false));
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
        }
        else
        {
            dmVMath::Vector4 transparent(1, 1, 1, 0);
            assert(CompSpineModelSetSlotColor(model, first, &transparent));
        }

        // The second mesh now occupies the first vertex range.
        Draw(graphics, world, UPLOAD, 3, 12);
        Draw(graphics, world, REUSE, 3, 12);

        // Restoring the default skin brings back both original meshes.
        assert(CompSpineModelSetSkin(model, 0, 0, 0));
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

    TestRenderCache(graphics, REMOVE_ATTACHMENT);
    TestRenderCache(graphics, HIDE_SLOT);
    TestRenderCache(graphics, REPLACE_SCENE);

    dmGraphics::DeleteContext(graphics);
    WindowClose(params.m_Window);
    WindowDelete(params.m_Window);
    return 0;
}
