// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

// From the repository root, compile and run with
// cc -Idefold-spine/include tests/native/test_animation.c defold-spine/commonsrc/spine/*.c -lm -o /tmp/test_spine_animation
// /tmp/test_spine_animation

#include <stdio.h>
#include <stdlib.h>
#include <spine/spine.h>

// The standalone runtime needs these host callbacks. The fixtures use no files or textures.
void _spAtlasPage_createTexture(spAtlasPage* page, const char* path) { abort(); }
void _spAtlasPage_disposeTexture(spAtlasPage* page) { abort(); }
char* _spUtil_readFile(const char* path, int* length) { abort(); }

// A Y-only key must blend from the current Y scale even when X has a different scale.
static int TestScaleY(spMixBlend blend)
{
    spBoneData data = {.scaleX = 1, .scaleY = 1};
    spBone bone = {.data = &data, .scaleX = 2, .scaleY = 1, .active = 1};
    spBone* bones[] = {&bone};
    spSkeleton skeleton = {.bonesCount = 1, .bones = bones};
    spScaleYTimeline* timeline = spScaleYTimeline_create(1, 0, 0);
    spScaleYTimeline_setFrame(timeline, 0, 0, 1.5f);
    spTimeline_apply(&timeline->super.super, &skeleton, -1, 0, NULL, NULL, 0.5f, blend, SP_MIX_DIRECTION_IN);
    spTimeline_dispose(&timeline->super.super);

    if (bone.scaleX == 2 && bone.scaleY == 1.25f)
        return 0;
    fprintf(stderr, "Scale Y blend %d expected (2, 1.25), got (%g, %g)\n", blend, bone.scaleX, bone.scaleY);
    return 1;
}

// Before the first RGB key, setup and first blending must leave the slot's alpha alone.
static int TestRGBBeforeFirstKey(spMixBlend blend, spColor expected)
{
    spBone bone = {.active = 1};
    spSlotData data = {.color = {1, 0.5f, 0, 1}};
    spSlot slot = {.data = &data, .bone = &bone, .color = {0, 0, 1, 0.25f}};
    spSlot* slots[] = {&slot};
    spSkeleton skeleton = {.slotsCount = 1, .slots = slots};
    spRGBTimeline* timeline = spRGBTimeline_create(1, 0, 0);
    spRGBTimeline_setFrame(timeline, 0, 1, 0, 1, 0);
    spTimeline_apply(&timeline->super.super, &skeleton, -1, 0, NULL, NULL, 0.5f, blend, SP_MIX_DIRECTION_IN);
    spTimeline_dispose(&timeline->super.super);

    spColor c = slot.color;
    if (c.r == expected.r && c.g == expected.g && c.b == expected.b && c.a == expected.a)
        return 0;
    fprintf(stderr, "RGB blend %d expected (%g, %g, %g, %g), got (%g, %g, %g, %g)\n",
            blend, expected.r, expected.g, expected.b, expected.a, c.r, c.g, c.b, c.a);
    return 1;
}

int main(void)
{
    int failures = TestScaleY(SP_MIX_BLEND_REPLACE);
    failures += TestScaleY(SP_MIX_BLEND_ADD);
    failures += TestRGBBeforeFirstKey(SP_MIX_BLEND_SETUP, (spColor){1, 0.5f, 0, 0.25f});
    failures += TestRGBBeforeFirstKey(SP_MIX_BLEND_FIRST, (spColor){0.5f, 0.25f, 0.5f, 0.25f});
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
