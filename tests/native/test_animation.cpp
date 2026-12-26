// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

// From the repository root, compile and run with
// c++ -std=c++11 -Idefold-spine/include tests/native/test_animation.cpp defold-spine/commonsrc/spine/*.cpp -o /tmp/test_spine_animation
// /tmp/test_spine_animation

#include <stdio.h>
#include <stdlib.h>
#include <spine/spine.h>

namespace spine
{
    SpineExtension* getDefaultExtension()
    {
        return new DefaultSpineExtension();
    }
}

// A Y-only key must blend from the current Y scale even when X has a different scale.
static int TestScaleY(bool add)
{
    spine::SkeletonData data;
    data.getBones().add(new spine::BoneData(0, "root", 0));
    spine::Skeleton skeleton(data);
    spine::BonePose& pose = skeleton.getRootBone()->getPose();
    pose.setScaleX(2);
    spine::ScaleYTimeline timeline(1, 0, 0);
    timeline.setFrame(0, 0, 1.5f);
    timeline.apply(skeleton, -1, 0, 0, 0.5f, spine::MixFrom_Current, add, false, false);

    if (pose.getScaleX() == 2 && pose.getScaleY() == 1.25f)
        return 0;
    fprintf(stderr, "Scale Y additive %d expected (2, 1.25), got (%g, %g)\n", add, pose.getScaleX(), pose.getScaleY());
    return 1;
}

// Before the first RGB key, setup and first blending must leave the slot's alpha alone.
static int TestRGBBeforeFirstKey(spine::MixFrom from, const spine::Color& expected)
{
    spine::SkeletonData data;
    spine::BoneData* bone = new spine::BoneData(0, "root", 0);
    data.getBones().add(bone);
    spine::SlotData* slot = new spine::SlotData(0, "slot", *bone);
    slot->getSetupPose().getColor().set(1, 0.5f, 0, 1);
    data.getSlots().add(slot);
    spine::Skeleton skeleton(data);
    spine::Color& c = skeleton.getSlots()[0]->getPose().getColor();
    c.set(0, 0, 1, 0.25f);
    spine::RGBTimeline timeline(1, 0, 0);
    timeline.setFrame(0, 1, 0, 1, 0);
    timeline.apply(skeleton, -1, 0, 0, 0.5f, from, false, false, false);

    if (c.r == expected.r && c.g == expected.g && c.b == expected.b && c.a == expected.a)
        return 0;
    fprintf(stderr, "RGB blend %d expected (%g, %g, %g, %g), got (%g, %g, %g, %g)\n",
            from, expected.r, expected.g, expected.b, expected.a, c.r, c.g, c.b, c.a);
    return 1;
}

int main()
{
    int failures = TestScaleY(false);
    failures += TestScaleY(true);
    failures += TestRGBBeforeFirstKey(spine::MixFrom_Setup, spine::Color(1, 0.5f, 0, 0.25f));
    failures += TestRGBBeforeFirstKey(spine::MixFrom_First, spine::Color(0.5f, 0.25f, 0.5f, 0.25f));
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
