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

int main()
{
    int failures = TestBatch(0, 3, 1);
    failures += TestBatch(32768, 32768, 1);
    failures += TestBatch(32768, 32769, 2);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
