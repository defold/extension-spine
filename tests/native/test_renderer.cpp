// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

// From the repository root, compile and run with
// c++ -std=c++11 -Idefold-spine/include tests/native/test_renderer.cpp defold-spine/commonsrc/spine/*.cpp -o /tmp/test_spine_renderer
// /tmp/test_spine_renderer

#include <stdio.h>
#include <stdlib.h>
#include <spine/spine.h>
#include <spine/SkeletonRenderer.h>

namespace spine
{
    SpineExtension* getDefaultExtension()
    {
        return new DefaultSpineExtension();
    }
}

static void AddMesh(spine::SkeletonData& data, spine::TextureRegion& region, const char* name, int vertex_count)
{
    using namespace spine;
    int index = (int) data.getSlots().size();
    SlotData* slot = new SlotData(index, name, *data.getBones()[0]);
    slot->setAttachmentName(name);
    data.getSlots().add(slot);

    Sequence* sequence = new Sequence(1, false);
    sequence->getRegions()[0] = &region;
    MeshAttachment* mesh = new MeshAttachment(name, sequence);
    mesh->setWorldVerticesLength(vertex_count * 2);
    mesh->getVertices().setSize(vertex_count * 2, 0);
    mesh->getRegionUVs().setSize(vertex_count * 2, 0);
    if (vertex_count)
    {
        mesh->getTriangles().add(0);
        mesh->getTriangles().add(1);
        mesh->getTriangles().add(vertex_count - 1);
    }
    mesh->updateSequence();
    data.getDefaultSkin()->setAttachment(index, name, mesh);
}

// A sparse mesh can exhaust the batch's 16-bit vertex range with very few indices.
// Empty geometry must not supply the color used to decide whether commands match.
static int TestBatch(int first_count, int second_count, int expected_commands)
{
    using namespace spine;
    TextureRegion first, second;
    first.setRendererObject(&first);
    second.setRendererObject(&first);
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    data.setDefaultSkin(new Skin("default"));
    data.getSkins().add(data.getDefaultSkin());
    AddMesh(data, first, "first", first_count);
    AddMesh(data, second, "second", second_count);
    Skeleton skeleton(data);
    skeleton.updateWorldTransform(Physics_None);
    SkeletonRenderer renderer;
    int commands = 0;
    int vertices = 0;
    for (RenderCommand* cmd = renderer.render(skeleton); cmd; cmd = cmd->next)
    {
        if (cmd->numIndices == 0 || cmd->indices[cmd->numIndices - 1] != cmd->numVertices - 1)
        {
            fprintf(stderr, "Invalid command for %d + %d vertices\n", first_count, second_count);
            return 1;
        }
        ++commands;
        vertices += cmd->numVertices;
    }
    if (commands == expected_commands && vertices == first_count + second_count)
        return 0;
    fprintf(stderr, "Expected %d commands for %d + %d vertices, got %d\n", expected_commands, first_count, second_count, commands);
    return 1;
}

// A default-skin attachment can remain on the slot when a skin-required
// bone becomes inactive. Its old world transform must no longer clip the art.
static int TestInactiveClip()
{
    using namespace spine;
    TextureRegion texture;
    SkeletonData data;
    BoneData* root = new BoneData(0, "root", 0);
    BoneData* bone = new BoneData(1, "mask", root);
    bone->setSkinRequired(true);
    data.getBones().add(root);
    data.getBones().add(bone);
    SlotData* mask = new SlotData(0, "mask", *bone);
    SlotData* art = new SlotData(1, "art", *root);
    mask->setAttachmentName("clip");
    art->setAttachmentName("quad");
    data.getSlots().add(mask);
    data.getSlots().add(art);
    Skin* base = new Skin("default");
    Skin* extra = new Skin("extra");
    extra->getBones().add(bone);
    data.setDefaultSkin(base);
    data.getSkins().add(base);
    data.getSkins().add(extra);

    ClippingAttachment* clip = new ClippingAttachment("clip");
    clip->setEndSlot(art);
    clip->setWorldVerticesLength(8);
    const float vertices[] = {30, 30, 30, 50, 50, 50, 50, 30};
    for (float v : vertices)
        clip->getVertices().add(v);
    base->setAttachment(0, "clip", clip);
    Sequence* sequence = new Sequence(1, false);
    sequence->getRegions()[0] = &texture;
    RegionAttachment* quad = new RegionAttachment("quad", sequence);
    quad->setWidth(10);
    quad->setHeight(10);
    quad->updateSequence();
    base->setAttachment(1, "quad", quad);

    Skeleton skeleton(data);
    SkeletonRenderer renderer;
    skeleton.setSkin(extra);
    skeleton.setupPoseSlots();
    skeleton.getSlots()[0]->getPose().getColor().a = 0;
    skeleton.updateWorldTransform(Physics_None);
    if (renderer.render(skeleton))
    {
        fprintf(stderr, "Transparent clipping slot on an active bone must still clip\n");
        return 1;
    }
    skeleton.setSkin(base);
    skeleton.setupPoseSlots();
    skeleton.updateWorldTransform(Physics_None);
    RenderCommand* cmd = renderer.render(skeleton);
    if (cmd && cmd->numIndices == 6)
        return 0;
    fprintf(stderr, "Inactive clipping bone hid the quad\n");
    return 1;
}

int main()
{
    int failures = TestBatch(0, 3, 1);
    failures += TestBatch(32768, 32768, 1);
    failures += TestBatch(32768, 32769, 2);
    failures += TestInactiveClip();
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
