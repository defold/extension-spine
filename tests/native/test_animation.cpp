// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

// From the repository root, compile and run with
// c++ -std=c++11 -Idefold-spine/include tests/native/test_animation.cpp defold-spine/commonsrc/spine/*.cpp -o /tmp/test_spine_animation
// /tmp/test_spine_animation

#include <math.h>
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

// A combined timeline must blend from setup on channels that have no earlier
// writer, while keeping the lower track's contribution on the other channels.
static int TestPartialBlend(bool replaceSomeChannels)
{
    using namespace spine;
    SkeletonData data;
    BoneData* bone = new BoneData(0, "root", 0);
    data.getBones().add(bone);
    bone->getSetupPose().setPosition(10, 20);
    data.getSlots().add(new SlotData(0, "slot", *bone));
    Skeleton skeleton(data);

    Animation lower("lower"), upper("upper"), empty("empty");
    Array<int> bones;
    bones.add(0);
    Array<Timeline*> timelines;
    TranslateXTimeline* x = new TranslateXTimeline(1, 0, 0);
    x->setFrame(0, 0, 3);
    timelines.add(x);
    ScaleYTimeline* y = new ScaleYTimeline(1, 0, 0);
    y->setFrame(0, 0, 2);
    timelines.add(y);
    RGBTimeline* rgb = new RGBTimeline(1, 0, 0);
    rgb->setFrame(0, 0, 0, 1, 0);
    timelines.add(rgb);
    lower.setTimelines(timelines, bones);
    lower.setDuration(1);

    timelines.clear();
    TranslateTimeline* xy = new TranslateTimeline(1, 0, 0);
    xy->setFrame(0, 0, 5, 5);
    timelines.add(xy);
    ScaleTimeline* scale = new ScaleTimeline(1, 0, 0);
    scale->setFrame(0, 0, 1.5f, 1.5f);
    timelines.add(scale);
    RGBATimeline* rgba = new RGBATimeline(1, 0, 0);
    rgba->setFrame(0, 0, 1, 1, 1, 0.5f);
    timelines.add(rgba);
    upper.setTimelines(timelines, bones);
    upper.setDuration(1);

    AnimationStateData state_data(data);
    AnimationState state(state_data);
    state.setAnimation(0, lower, true);
    state.setAnimation(1, upper, true).setAlpha(0.5f);
    BonePose& pose = skeleton.getRootBone()->getPose();
    Color& color = skeleton.getSlots()[0]->getPose().getColor();
    for (int frame = 0; frame < 6; ++frame)
    {
        state.update(0.125f);
        state.apply(skeleton);
        if (pose.getX() != 14 || pose.getY() != 22.5f || pose.getScaleX() != 1.25f || pose.getScaleY() != 1.75f ||
            color.r != 0.5f || color.a != 0.75f)
        {
            fprintf(stderr, "Partial blend frame %d got position (%g, %g), scale (%g, %g), red %g, alpha %g\n",
                    frame, pose.getX(), pose.getY(), pose.getScaleX(), pose.getScaleY(), color.r, color.a);
            return 1;
        }
    }

    // Replacing X, scale Y and RGB must let Y, scale X and alpha fade out.
    // Check halfway, at the end and after the outgoing entry is removed.
    TrackEntry& next = state.setAnimation(1, replaceSomeChannels ? lower : empty, false);
    next.setMixDuration(0.5f);
    for (int frame = 0; frame < 3; ++frame)
    {
        state.update(0.25f);
        state.apply(skeleton);
        float weight = frame == 0 ? 0.25f : 0.0f;
        if (pose.getX() != 13 + 2 * weight || pose.getY() != 20 + 5 * weight ||
            pose.getScaleX() != 1 + 0.5f * weight || pose.getScaleY() != 2 - 0.5f * weight ||
            color.r != weight || color.a != 1 - 0.5f * weight || (frame == 2 && next.getMixingFrom()))
        {
            fprintf(stderr, "Partial mix out (replace %d) frame %d got position (%g, %g), scale (%g, %g), red %g, alpha %g\n",
                    replaceSomeChannels, frame, pose.getX(), pose.getY(), pose.getScaleX(), pose.getScaleY(), color.r, color.a);
            return 1;
        }
    }
    return 0;
}

// Before a combined timeline's first key, X belongs to a lower track while
// Y must fade from the outgoing entry on this track back to its setup pose.
static int TestDelayedFirstKey(bool previousKeysX)
{
    using namespace spine;
    SkeletonData data;
    BoneData* bone = new BoneData(0, "root", 0);
    bone->getSetupPose().setPosition(10, 20);
    data.getBones().add(bone);
    Skeleton skeleton(data);
    Animation lower("lower"), previous("previous"), next("next");
    Array<int> bones;
    bones.add(0);
    Array<Timeline*> timelines;
    TranslateXTimeline* x = new TranslateXTimeline(1, 0, 0);
    x->setFrame(0, 0, 3);
    timelines.add(x);
    lower.setTimelines(timelines, bones);
    if (previousKeysX)
    {
        TranslateTimeline* previousXY = new TranslateTimeline(1, 0, 0);
        previousXY->setFrame(0, 0, 9, 5);
        timelines[0] = previousXY;
    }
    else
    {
        TranslateYTimeline* y = new TranslateYTimeline(1, 0, 0);
        y->setFrame(0, 0, 5);
        timelines[0] = y;
    }
    previous.setTimelines(timelines, bones);
    TranslateTimeline* xy = new TranslateTimeline(1, 0, 0);
    xy->setFrame(0, 0.75f, 5, 5);
    timelines[0] = xy;
    next.setTimelines(timelines, bones);
    next.setDuration(1);

    AnimationStateData state_data(data);
    AnimationState state(state_data);
    state.setAnimation(0, lower, false);
    state.setAnimation(1, previous, false);
    state.apply(skeleton);
    TrackEntry& entry = state.setAnimation(1, next, false);
    entry.setMixDuration(0.5f);
    BonePose& pose = skeleton.getRootBone()->getPose();
    const float expectedY[] = {23.75f, 22.5f, 21.25f, 20, 20, 25};
    for (int frame = 0; frame < 6; ++frame)
    {
        state.update(0.125f);
        state.apply(skeleton);
        // The replacement leaves X untouched before its first key. If the
        // previous entry also animated X, it must fade to the lower track.
        float expectedX = frame == 5 ? 15 : 13;
        if (previousKeysX && frame < 4)
            expectedX += 6 * (1 - 0.25f * (frame + 1));
        if (pose.getX() != expectedX || pose.getY() != expectedY[frame] ||
            (frame == 0 && (entry.getTimelineMixFrom(0, 0) != MixFrom_Current || entry.getTimelineMixFrom(0, 1) != MixFrom_First)))
        {
            fprintf(stderr, "Delayed first key frame %d got position (%g, %g)\n", frame, pose.getX(), pose.getY());
            return 1;
        }
    }
    return 0;
}

// A shorter transition interrupts the fade. Both incoming keys match the
// lower track, so activating either key should not make X jump.
static int TestInterruptedFade(bool combined, float firstKey, float secondKey, float alpha, bool additive)
{
    using namespace spine;
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton skeleton(data);
    Animation lower("lower"), previous("previous"), first("first"), second("second");
    Array<int> bones;
    bones.add(0);
    Array<Timeline*> timelines;
    auto keyX = [&](Animation& animation, float time) {
        if (time < 0) return; // No X timeline.
        TranslateXTimeline* x = new TranslateXTimeline(1, 0, 0);
        x->setFrame(0, time, 0);
        Array<Timeline*> keys;
        keys.add(x);
        animation.setTimelines(keys, bones);
        animation.setDuration(2);
    };
    keyX(lower, 0);
    keyX(first, firstKey);
    keyX(second, secondKey);
    if (combined)
    {
        TranslateTimeline* xy = new TranslateTimeline(1, 0, 0);
        xy->setFrame(0, 0, 100, 20);
        timelines.add(xy);
    }
    else
    {
        TranslateXTimeline* x = new TranslateXTimeline(1, 0, 0);
        x->setFrame(0, 0, 100);
        timelines.add(x);
    }
    previous.setTimelines(timelines, bones);

    AnimationStateData state_data(data);
    AnimationState state(state_data);
    state.setAnimation(0, lower, false);
    state.setAnimation(1, previous, false).setAdditive(additive);
    state.apply(skeleton);
    state.setAnimation(1, first, false).setMixDuration(1);
    state.update(0.25f);
    state.apply(skeleton);
    TrackEntry& last = state.setAnimation(1, second, false);
    last.setMixDuration(0.25f);
    last.setAlpha(alpha);

    // At the midpoint the first fade has 62.5% left and the second has 50%.
    const float weights[] = {0.75f, 0.3125f, 0, 0};
    BonePose& pose = skeleton.getRootBone()->getPose();
    for (int frame = 0; frame < 4; ++frame)
    {
        state.update(frame == 0 ? 0.0f : 0.125f);
        state.apply(skeleton);
        float expectedX = 100 * weights[frame];
        float expectedY = combined ? 20 * weights[frame] : 0;
        // An additive offset fades independently. The first replacement
        // then consumes 25% of it at the start and 37.5% * 50% halfway.
        if (additive && frame < 2)
            expectedX *= frame == 0 ? 0.75f : 1 - 0.375f * 0.5f;
        if (!(fabsf(pose.getX() - expectedX) <= 0.0001f && fabsf(pose.getY() - expectedY) <= 0.0001f))
        {
            fprintf(stderr, "Interrupted fade (XY %d, keys %g/%g, alpha %g) frame %d expected (%g, %g), got (%g, %g)\n",
                    combined, firstKey, secondKey, alpha, frame, expectedX, expectedY, pose.getX(), pose.getY());
            return 1;
        }
    }
    return 0;
}

static void KeyAdditiveChannels(spine::Animation& animation, float firstKey, float value)
{
    using namespace spine;
    Array<int> bones;
    bones.add(0);
    Array<Timeline*> timelines;
    RotateTimeline* rotate = new RotateTimeline(1, 0, 0);
    rotate->setFrame(0, firstKey, value);
    timelines.add(rotate);
    ScaleTimeline* scale = new ScaleTimeline(1, 0, 0);
    scale->setFrame(0, firstKey, 1 + value, 1 + value);
    timelines.add(scale);
    ShearXTimeline* shear = new ShearXTimeline(1, 0, 0);
    shear->setFrame(0, firstKey, value);
    timelines.add(shear);
    PathConstraintPositionTimeline* position = new PathConstraintPositionTimeline(1, 0, 0);
    position->setFrame(0, firstKey, value);
    timelines.add(position);
    PathConstraintMixTimeline* mix = new PathConstraintMixTimeline(1, 0, 0);
    mix->setFrame(0, firstKey, 0, value, 0);
    timelines.add(mix);
    SliderTimeline* time = new SliderTimeline(1, 0, 1);
    time->setFrame(0, firstKey, value);
    timelines.add(time);
    SliderMixTimeline* sliderMix = new SliderMixTimeline(1, 0, 1);
    sliderMix->setFrame(0, firstKey, value);
    timelines.add(sliderMix);
    animation.setTimelines(timelines, bones);
    animation.setDuration(1);
}

// An additive offset interrupts a fade to an unkeyed animation. Before
// its first key the offset must leave the fading bone and constraint poses alone.
static int TestAdditiveInterruption(bool delayed)
{
    using namespace spine;
    Animation sliderAnimation("slider");
    SkeletonData data;
    BoneData* root = new BoneData(0, "root", 0);
    data.getBones().add(root);
    data.getBones().add(new BoneData(1, "moving", root));
    data.getSlots().add(new SlotData(0, "path", *root));
    PathConstraintData* path = new PathConstraintData("path");
    path->getBones().add(data.getBones()[1]);
    path->setSlot(*data.getSlots()[0]);
    path->getSetupPose().setPosition(0);
    path->getSetupPose().setMixX(0);
    data.getConstraints().add(path);
    SliderData* slider = new SliderData("slider");
    slider->setAnimation(sliderAnimation);
    slider->getSetupPose().setMix(0);
    data.getConstraints().add(slider);
    Skeleton skeleton(data);

    Animation lower("lower"), previous("previous"), empty("empty"), offset("offset");
    if (!delayed)
    {
        KeyAdditiveChannels(lower, 0, 0);
    }
    KeyAdditiveChannels(previous, 0, 0.8f);
    KeyAdditiveChannels(offset, delayed ? 0.375f : 0, delayed ? 0 : 0.2f);

    AnimationStateData state_data(data);
    AnimationState state(state_data);
    state.setAnimation(0, lower, false);
    state.setAnimation(1, previous, false);
    state.apply(skeleton);
    state.setAnimation(1, empty, false).setMixDuration(1);
    state.update(0.5f);
    state.apply(skeleton);
    TrackEntry& entry = state.setAnimation(1, offset, false);
    entry.setAdditive(true);
    entry.setMixDuration(0.5f);

    // At the midpoint the old value contributes 0.8 * 0.25 * 0.5.
    // Without a lower key, a delayed offset must not fade it a second time.
    const float immediate[] = {0.2f, 0.175f, 0.2f, 0.2f};
    const float late[] = {0.1f, 0.025f, 0, 0};
    int failures = 0;
    for (int frame = 0; frame < 4; ++frame)
    {
        state.update(frame == 0 ? 0.25f : 0.125f);
        state.apply(skeleton);
        float expected = delayed ? late[frame] : immediate[frame];
        BonePose& bone = skeleton.getRootBone()->getPose();
        PathConstraintPose& pathPose = static_cast<PathConstraint*>(skeleton.getConstraints()[0])->getPose();
        SliderPose& sliderPose = static_cast<Slider*>(skeleton.getConstraints()[1])->getPose();
        struct Channel
        {
            const char* name;
            float offset;
        };
        const Channel channels[] = {
            { "rotation", bone.getRotation() }, { "shear X", bone.getShearX() },
            { "scale X", bone.getScaleX() - 1 }, { "scale Y", bone.getScaleY() - 1 },
            { "path position", pathPose.getPosition() }, { "path mix", pathPose.getMixX() },
            { "slider time", sliderPose.getTime() }, { "slider mix", sliderPose.getMix() }
        };
        for (size_t i = 0; i < sizeof(channels) / sizeof(channels[0]); ++i)
        {
            if (!(fabsf(channels[i].offset - expected) <= 0.0001f))
            {
                fprintf(stderr, "Additive %s (delayed %d) frame %d expected offset %g, got %g\n",
                        channels[i].name, delayed, frame, expected, channels[i].offset);
                ++failures;
            }
        }
    }
    return failures;
}

// Each transition has one progress value per pose, even with multiple
// channels, partial weights and gaps in a chain of interrupted fades.
static int TestMixProgress(bool gap)
{
    using namespace spine;
    struct CountingInterpolation : Interpolation
    {
        int calls = 0;
        float apply(float a) override
        {
            ++calls;
            return a * a;
        }
    } curve;
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton skeleton(data);
    Animation keyed("keyed"), empty("empty");
    Array<int> bones;
    bones.add(0);
    Array<Timeline*> timelines;
    TranslateTimeline* xy = new TranslateTimeline(1, 0, 0);
    xy->setFrame(0, 0, 100, 20);
    timelines.add(xy);
    keyed.setTimelines(timelines, bones);

    AnimationStateData state_data(data);
    AnimationState state(state_data);
    state.setAnimation(0, keyed, false);
    state.apply(skeleton);
    for (int i = 1; i <= 5; ++i)
    {
        TrackEntry& entry = state.setAnimation(0, gap && i == 2 ? empty : keyed, false);
        entry.setMixDuration(1);
        entry.setMixInterpolation(curve);
        entry.setAlpha(0.5f);
        state.update(0.125f);
        curve.calls = 0;
        state.apply(skeleton);

        float expected = 1;
        for (int j = 1; j <= i; ++j)
        {
            float t = (i - j + 1) * 0.125f;
            float target = gap && j == 2 ? 0 : 0.5f;
            expected += (target - expected) * t * t;
        }
        BonePose& pose = skeleton.getRootBone()->getPose();
        if (curve.calls != i || !(fabsf(pose.getX() - 100 * expected) <= 0.0001f && fabsf(pose.getY() - 20 * expected) <= 0.0001f))
        {
            fprintf(stderr, "Mix progress (gap %d) expected %d calls and weight %g, got %d calls and pose (%g, %g)\n",
                    gap, i, expected, curve.calls, pose.getX(), pose.getY());
            return 1;
        }
    }
    return 0;
}

// Delaying the current entry removes the whole track from the pose. When
// it resumes, both its interrupted fade and the upper track's blend source
// must be rebuilt, even if no time has passed.
static int TestInterruptedTrackDelay(bool useMixDuration)
{
    using namespace spine;
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton skeleton(data);
    Animation previous("previous"), empty("empty"), next("next");
    Array<int> bones;
    bones.add(0);
    Array<Timeline*> timelines;
    TranslateXTimeline* x = new TranslateXTimeline(1, 0, 0);
    x->setFrame(0, 0, 100);
    timelines.add(x);
    previous.setTimelines(timelines, bones);
    x = new TranslateXTimeline(1, 0, 0);
    x->setFrame(0, 0, 0);
    timelines[0] = x;
    next.setTimelines(timelines, bones);

    AnimationStateData state_data(data);
    AnimationState state(state_data);
    state.setAnimation(0, previous, false);
    state.setAnimation(1, next, false).setAlpha(0);
    state.apply(skeleton);
    state.setAnimation(0, empty, false).setMixDuration(1);
    state.update(0.25f);
    state.apply(skeleton);
    TrackEntry& current = state.setAnimation(0, next, false);
    current.setMixDuration(1);
    state.update(0.25f);
    state.apply(skeleton);
    BonePose& pose = skeleton.getRootBone()->getPose();
    float before = pose.getX();
    if (useMixDuration)
    {
        current.setMixDuration(1, 1);
    }
    else
    {
        current.setDelay(1);
    }
    state.apply(skeleton);
    float delayed = pose.getX();
    // Changing another track discards the weights of the delayed track.
    state.setAnimation(2, empty, false);
    state.apply(skeleton);
    if (useMixDuration)
    {
        current.setMixDuration(1, 0);
    }
    else
    {
        current.setDelay(0);
    }
    state.apply(skeleton);
    if (before == 37.5f && delayed == 0 && pose.getX() == before)
        return 0;
    fprintf(stderr, "Track delay (mix duration %d) expected X 37.5, 0, 37.5, got %g, %g, %g\n",
            useMixDuration, before, delayed, pose.getX());
    return 1;
}

static void KeyTranslation(spine::Animation& animation, float value, spine::TranslateXTimeline* x, bool xFirst)
{
    using namespace spine;
    Array<int> bones;
    bones.add(0);
    Array<Timeline*> timelines;
    TranslateTimeline* xy = new TranslateTimeline(1, 0, 0);
    xy->setFrame(0, 0, value, value);
    if (x && xFirst)
        timelines.add(x);
    timelines.add(xy);
    if (x && !xFirst)
        timelines.add(x);
    animation.setTimelines(timelines, bones);
    animation.setDuration(1);
}

// Swapping a clip mid-fade can change the number of channels even when
// the timeline count stays the same. Both sides must use the new layout.
static int TestSwapDuringFade(bool tint)
{
    using namespace spine;
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    SlotData* slot = new SlotData(0, "slot", *data.getBones()[0]);
    slot->getSetupPose().setHasDarkColor(true);
    data.getSlots().add(slot);
    Skeleton skeleton(data);
    Animation previous("previous"), combined("combined"), replacement("replacement");
    KeyTranslation(previous, 100, 0, false);
    TranslateXTimeline* x = new TranslateXTimeline(1, 0, 0);
    x->setFrame(0, 0, 0);
    KeyTranslation(combined, 0, x, false);

    Array<int> bones;
    bones.add(0);
    Array<Timeline*> timelines;
    if (tint)
    {
        RGBA2Timeline* color = new RGBA2Timeline(1, 0, 0);
        color->setFrame(0, 0, 1, 1, 1, 0.75f, 0.5f, 0.5f, 0.5f);
        timelines.add(color);
    }
    else
    {
        TranslateYTimeline* y = new TranslateYTimeline(1, 0, 0);
        y->setFrame(0, 0, 0);
        timelines.add(y);
    }
    x = new TranslateXTimeline(1, 0, 0);
    x->setFrame(0, 0, 0);
    timelines.add(x);
    replacement.setTimelines(timelines, bones);
    replacement.setDuration(1);

    AnimationStateData state_data(data);
    AnimationState state(state_data);
    TrackEntry& outgoing = state.setAnimation(0, previous, false);
    state.apply(skeleton);
    TrackEntry& incoming = state.setAnimation(0, combined, false);
    incoming.setMixDuration(1);
    state.update(0.25f);
    state.apply(skeleton);
    incoming.setAnimation(replacement);
    state.apply(skeleton);
    BonePose& pose = skeleton.getRootBone()->getPose();
    float alpha = skeleton.getSlots()[0]->getPose().getColor().a;
    if (pose.getX() != 75 || pose.getY() != 75 || alpha != (tint ? 0.9375f : 1))
    {
        fprintf(stderr, "Incoming swap (tint %d) expected XY (75, 75), got (%g, %g), alpha %g\n", tint, pose.getX(), pose.getY(), alpha);
        return 1;
    }

    outgoing.setAnimation(combined);
    state.apply(skeleton);
    if (pose.getX() == 0 && pose.getY() == 0)
        return 0;
    fprintf(stderr, "Outgoing swap expected XY (0, 0), got (%g, %g)\n", pose.getX(), pose.getY());
    return 1;
}

// Translate and TranslateX both write X. Both timelines still apply, but
// the transition must consume the X weight only once, just as it does for Y.
static int TestOverlappingTimelines(bool overlapOutgoing)
{
    using namespace spine;
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton skeleton(data);
    Animation previous("previous"), empty("empty"), next("next");
    TranslateXTimeline* x = new TranslateXTimeline(1, 0, 0);
    x->setFrame(0, 0, 0);
    KeyTranslation(previous, 100, overlapOutgoing ? x : 0, false);
    KeyTranslation(next, 0, overlapOutgoing ? 0 : x, false);

    AnimationStateData state_data(data);
    AnimationState state(state_data);
    state.setAnimation(0, previous, false);
    state.apply(skeleton);
    state.setAnimation(0, empty, false).setMixDuration(1);
    state.update(0.25f);
    state.apply(skeleton);
    state.setAnimation(0, next, false).setMixDuration(1);
    state.update(0.25f);

    // The old XY key contributes 100 * 0.5 * 0.75. The extra X key
    // blends toward zero by 0.5 on the way out or 0.25 on the way in.
    float expectedX = 37.5f * (overlapOutgoing ? 0.5f : 0.75f);
    for (int pass = 0; pass < 2; ++pass)
    {
        state.apply(skeleton);
        BonePose& pose = skeleton.getRootBone()->getPose();
        if (pose.getX() != expectedX || pose.getY() != 37.5f)
        {
            fprintf(stderr, "Overlapping timelines (outgoing %d) pass %d expected (%g, 37.5), got (%g, %g)\n",
                    overlapOutgoing, pass, expectedX, pose.getX(), pose.getY());
            return 1;
        }
    }
    return 0;
}

// A lower track makes the delayed X key leave the current value alone.
// The active XY timeline still replaces X, regardless of timeline order.
static int TestDelayedOverlap(bool interrupted, bool xFirst)
{
    using namespace spine;
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton skeleton(data);
    Animation lower("lower"), previous("previous"), empty("empty"), next("next");
    KeyTranslation(lower, 0, 0, false);
    KeyTranslation(previous, 100, 0, false);
    TranslateXTimeline* x = new TranslateXTimeline(1, 0, 0);
    x->setFrame(0, 0.5f, 0);
    KeyTranslation(next, 0, x, xFirst);

    AnimationStateData state_data(data);
    AnimationState state(state_data);
    state.setAnimation(0, lower, false);
    state.setAnimation(1, previous, false);
    state.apply(skeleton);
    if (interrupted)
    {
        state.setAnimation(1, empty, false).setMixDuration(1);
        state.update(0.25f);
        state.apply(skeleton);
    }
    state.setAnimation(1, next, false).setMixDuration(1);
    for (int step = 1; step <= 2; ++step)
    {
        state.update(0.25f);
        state.apply(skeleton);
        float fade = 1 - step * 0.25f;
        float expectedY = 100 * fade * (interrupted ? fade - 0.25f : 1);
        float expectedX = step == 1 ? expectedY : expectedY * fade;
        BonePose& pose = skeleton.getRootBone()->getPose();
        if (pose.getX() != expectedX || pose.getY() != expectedY)
        {
            fprintf(stderr, "Delayed overlap (interrupted %d, X first %d) step %d expected (%g, %g), got (%g, %g)\n",
                    interrupted, xFirst, step, expectedX, expectedY, pose.getX(), pose.getY());
            return 1;
        }
    }
    return 0;
}

// Resets on separate physics constraints share a property ID, but have no
// fade weights. Each entry should still evaluate its XY curve only once.
static int TestInstantTimelineOverlap()
{
    using namespace spine;
    struct CountingTranslation : TranslateTimeline
    {
        int m_Calls;

        CountingTranslation() : TranslateTimeline(1, 0, 0), m_Calls(0) {}

        void _apply(BonePose& pose, BonePose& setup, float time, float alpha, MixFrom from, bool add, bool out) override
        {
            ++m_Calls;
            TranslateTimeline::_apply(pose, setup, time, alpha, from, add, out);
        }
    };

    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Animation animation("resets");
    Array<int> bones;
    bones.add(0);
    Array<Timeline*> timelines;
    CountingTranslation* xy = new CountingTranslation();
    xy->setFrame(0, 0, 10, 20);
    timelines.add(xy);
    for (int i = 0; i < 2; ++i)
    {
        PhysicsConstraintData* physics = new PhysicsConstraintData(i == 0 ? "first" : "second");
        physics->setBone(*data.getBones()[0]);
        data.getConstraints().add(physics);
        PhysicsConstraintResetTimeline* reset = new PhysicsConstraintResetTimeline(1, i);
        reset->setFrame(0, 0.75f);
        timelines.add(reset);
    }
    animation.setTimelines(timelines, bones);
    animation.setDuration(1);
    if (!animation.hasTimeline(timelines[1]->getPropertyIds()[0]))
    {
        fprintf(stderr, "Missing physics reset in the animation property index\n");
        return 1;
    }

    Skeleton skeleton(data);
    AnimationStateData state_data(data);
    AnimationState state(state_data);
    for (int entries = 1; entries <= 3; ++entries)
    {
        state.setAnimation(0, animation, true).setMixDuration(1);
        state.update(0.125f);
        xy->m_Calls = 0;
        state.apply(skeleton);
        if (xy->m_Calls != entries)
        {
            fprintf(stderr, "Physics resets expected %d XY evaluations, got %d\n", entries, xy->m_Calls);
            return 1;
        }
    }
    return 0;
}

// Global wind and gravity both target index -1. During an interruption,
// only the wind key should consume the outgoing wind's weight. Applying
// the same pose again must not pick up a weight from the preceding frame.
static int TestGlobalPhysicsWeights()
{
    using namespace spine;
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    PhysicsConstraintData* physics = new PhysicsConstraintData("physics");
    physics->setBone(*data.getBones()[0]);
    physics->setWindGlobal(true);
    physics->setGravityGlobal(true);
    data.getConstraints().add(physics);
    Skeleton skeleton(data);
    Animation previous("previous"), empty("empty"), next("next");
    Array<int> bones;
    Array<Timeline*> timelines;
    PhysicsConstraintWindTimeline* wind = new PhysicsConstraintWindTimeline(1, 0, -1);
    wind->setFrame(0, 0, 1);
    timelines.add(wind);
    previous.setTimelines(timelines, bones);
    wind = new PhysicsConstraintWindTimeline(1, 0, -1);
    wind->setFrame(0, 0, 0);
    PhysicsConstraintGravityTimeline* gravity = new PhysicsConstraintGravityTimeline(1, 0, -1);
    gravity->setFrame(0, 0, 0);
    timelines[0] = wind;
    timelines.add(gravity);
    next.setTimelines(timelines, bones);

    AnimationStateData state_data(data);
    AnimationState state(state_data);
    state.setAnimation(0, previous, false);
    state.apply(skeleton);
    state.setAnimation(0, empty, false).setMixDuration(1);
    state.update(0.25f);
    state.apply(skeleton);
    state.setAnimation(0, next, false).setMixDuration(1);
    state.update(0.25f);
    for (int pass = 0; pass < 2; ++pass)
    {
        state.apply(skeleton);
        PhysicsConstraintPose& pose = skeleton.getPhysicsConstraints()[0]->getPose();
        if (pose.getWind() != 0.375f || pose.getGravity() != 0)
        {
            fprintf(stderr, "Global physics pass %d expected (0.375, 0), got (%g, %g)\n", pass, pose.getWind(), pose.getGravity());
            return 1;
        }
    }
    return 0;
}

// Additive tint in Defold supplies its own base and requests Current even
// without a lower RGB timeline. A late color key must let red fade to white.
static int TestDelayedTintOverride()
{
    using namespace spine;
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    data.getSlots().add(new SlotData(0, "slot", *data.getBones()[0]));
    Skeleton skeleton(data);
    Animation previous("red"), next("blue");
    Array<int> bones;
    Array<Timeline*> timelines;
    RGBTimeline* red = new RGBTimeline(1, 0, 0);
    red->setFrame(0, 0, 1, 0, 0);
    timelines.add(red);
    previous.setTimelines(timelines, bones);
    RGBTimeline* blue = new RGBTimeline(1, 0, 0);
    blue->setFrame(0, 0.75f, 0, 0, 1);
    timelines[0] = blue;
    next.setTimelines(timelines, bones);
    next.setDuration(1);

    AnimationStateData state_data(data);
    AnimationState state(state_data);
    state.setAnimation(1, previous, false);
    state.apply(skeleton);
    TrackEntry& entry = state.setAnimation(1, next, false);
    entry.setAdditive(true);
    entry.setMixFromOverride([](Timeline&, MixFrom) { return MixFrom_Current; });
    entry.setMixDuration(0.5f);
    Color& color = skeleton.getSlots()[0]->getPose().getColor();
    const Color expected[] = {Color(1, 0.5f, 0.5f, 1), Color(1, 1, 1, 1), Color(0, 0, 1, 1)};
    for (int frame = 0; frame < 3; ++frame)
    {
        color.set(1, 1, 1, 1);
        state.update(0.25f);
        state.apply(skeleton);
        if (color.r != expected[frame].r || color.g != expected[frame].g || color.b != expected[frame].b)
        {
            fprintf(stderr, "Delayed tint frame %d got (%g, %g, %g)\n", frame, color.r, color.g, color.b);
            return 1;
        }
    }
    return 0;
}

int main()
{
    int failures = TestPartialBlend(false);
    failures += TestPartialBlend(true);
    failures += TestDelayedFirstKey(false);
    failures += TestDelayedFirstKey(true);
    failures += TestInterruptedFade(false, 1.5f, -1, 1, false);
    failures += TestInterruptedFade(true, 1.5f, -1, 1, false);
    failures += TestInterruptedFade(true, 1.5f, 1.5f, 1, false);
    failures += TestInterruptedFade(false, 0, -1, 1, true);
    // Either incoming track can start writing X at the interruption's midpoint.
    failures += TestInterruptedFade(true, 0.375f, -1, 1, false);
    failures += TestInterruptedFade(false, -1, 0.125f, 0, false);
    failures += TestInterruptedFade(true, -1, 0.125f, 0.5f, false);
    failures += TestInterruptedFade(true, -1, 0.125f, 1, false);
    failures += TestAdditiveInterruption(false);
    failures += TestAdditiveInterruption(true);
    failures += TestMixProgress(false);
    failures += TestMixProgress(true);
    failures += TestInterruptedTrackDelay(false);
    failures += TestInterruptedTrackDelay(true);
    failures += TestSwapDuringFade(false);
    failures += TestSwapDuringFade(true);
    failures += TestOverlappingTimelines(false);
    failures += TestOverlappingTimelines(true);
    failures += TestDelayedOverlap(false, false);
    failures += TestDelayedOverlap(false, true);
    failures += TestDelayedOverlap(true, false);
    failures += TestDelayedOverlap(true, true);
    failures += TestInstantTimelineOverlap();
    failures += TestGlobalPhysicsWeights();
    failures += TestDelayedTintOverride();
    failures += TestScaleY(false);
    failures += TestScaleY(true);
    failures += TestRGBBeforeFirstKey(spine::MixFrom_Setup, spine::Color(1, 0.5f, 0, 0.25f));
    failures += TestRGBBeforeFirstKey(spine::MixFrom_First, spine::Color(0.5f, 0.25f, 0.5f, 0.25f));
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
