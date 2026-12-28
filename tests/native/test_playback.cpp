// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

// c++ -std=c++11 -Idefold-spine/include tests/native/test_playback.cpp defold-spine/commonsrc/spine/*.cpp -o /tmp/test_spine_playback
// /tmp/test_spine_playback

#include <stdio.h>
#include <stdlib.h>
#include <spine/spine.h>
#include "../../defold-spine/src/spine_animation_reload.h"

namespace spine
{
    SpineExtension* getDefaultExtension() { return new DefaultSpineExtension(); }
}

using namespace spine;

static void RecordEvent(AnimationState*, EventType type, TrackEntry*, Event* event, void* context)
{
    Array<int>& log = *(Array<int>*)context;
    if (type == EventType_Event)
        log.add(event->getInt());
    if (type == EventType_Complete)
        log.add(-1);
}

static void KeyEvents(Animation& animation, EventData& data, const float* times, int count)
{
    Array<int> bones;
    Array<Timeline*> timelines;
    EventTimeline* timeline = new EventTimeline(count);
    for (int i = 0; i < count; ++i)
    {
        Event* event = new Event(times[i], data);
        event->setInt(i);
        timeline->setFrame(i, *event);
    }
    timelines.add(timeline);
    animation.setTimelines(timelines, bones);
    animation.setDuration(1);
}

static int TestReverseEvents()
{
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton skeleton(data);
    EventData event("event");
    Animation clip("clip");
    const float times[] = {0.125f, 0.1875f, 0.75f, 0.875f, 0.875f, 0.9375f};
    KeyEvents(clip, event, times, 6);
    Array<int> log;
    AnimationStateData settings(data);
    AnimationState state(settings);
    state.setListener(RecordEvent, &log);
    state.setAnimation(0, clip, true).setReverse(true);
    // Cross multiple keys, land on a key, then wrap. Keys at the same
    // time keep their authored order. Completion separates the two spans.
    const float steps[] = {0.25f, 0.5f, 0.5f};
    for (float dt : steps)
    {
        state.update(dt);
        state.apply(skeleton);
    }
    const int expected[] = {5, 3, 4, 2, 1, 0, -1, 5, 3, 4, 2};
    if (log.size() != sizeof(expected) / sizeof(expected[0]))
    {
        fprintf(stderr, "Unexpected reverse event count %zu\n", log.size());
        return 1;
    }
    for (size_t i = 0; i < log.size(); ++i)
    {
        if (log[i] != expected[i])
        {
            fprintf(stderr, "Reverse event %zu expected %d, got %d\n", i, expected[i], log[i]);
            return 1;
        }
    }
    return 0;
}

static uint64_t AnimationId(const char* name)
{
    return name[0];
}

template <typename FindAnimation>
static TrackEntry* ReloadTrack(AnimationState& state, Skeleton& skeleton, TrackEntry* source, FindAnimation find)
{
    dmSpine::AnimationReload reload;
    reload.Capture(source, AnimationId);
    reload.Restore(state, [&](int, uint64_t id) { return find(id); }, [&]() { state.apply(skeleton); });
    return state.getTrack(0);
}

static int TestReloadEvents()
{
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton skeleton(data);
    EventData event("event");
    Animation clip("clip");
    const float times[] = {0, 0.1f, 0.25f};
    KeyEvents(clip, event, times, 3);
    AnimationStateData settings(data);
    AnimationState before(settings);
    TrackEntry& entry = before.setAnimation(0, clip, true);
    // Reload before the first frame, immediately after an event, and
    // after a complete loop. The next update must only emit new events.
    const float steps[] = {0, 0.05f, 0.10f, 0.9f, 0.10f};
    for (float dt : steps)
    {
        if (dt)
        {
            dmSpine::UpdatePlayback(before, dt);
            before.apply(skeleton);
        }
        Array<int> log;
        Skeleton restored(data);
        AnimationState after(settings);
        ReloadTrack(after, restored, &entry, [&](uint64_t) { return &clip; });
        after.setListener(RecordEvent, &log);
        dmSpine::UpdatePlayback(after, 0.01f);
        after.apply(restored);
        if (dt ? log.size() != 0 : (log.size() != 1 || log[0] != 0))
        {
            fprintf(stderr, "Unexpected events on first update after reload at %g\n", entry.getTrackTime());
            return 1;
        }
        log.clear();
        dmSpine::UpdatePlayback(after, 0.11f);
        after.apply(restored);
        int next_event = entry.getAnimationTime() < 0.1f ? 1 : 2;
        if (log.size() != 1 || log[0] != next_event)
        {
            fprintf(stderr, "Lost next event after reload at %g\n", entry.getTrackTime());
            return 1;
        }
    }
    return 0;
}

static int TestReloadPendingSeek()
{
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton original(data), restored(data);
    EventData event("event");
    Animation clip("clip");
    const float times[] = {0, 0.1f, 0.25f, 0.75f};
    KeyEvents(clip, event, times, 4);
    Array<int> events;
    AnimationStateData settings(data);
    AnimationState before(settings), after(settings);
    TrackEntry& first = before.setAnimation(0, clip, true);
    TrackEntry& second = before.setAnimation(1, clip, true);
    dmSpine::UpdatePlayback(before, 0.05f);
    before.apply(original);
    dmSpine::SeekTrack(first, 0.5f);
    dmSpine::SeekTrack(second, 0.8f);
    dmSpine::AnimationReload reload;
    reload.Capture(&first, AnimationId);
    reload.Capture(&second, AnimationId);
    reload.Restore(after, [&](int, uint64_t) { return &clip; }, [&]() { after.apply(restored); });
    after.setListener(RecordEvent, &events);
    if (!after.getTrack(0) || after.getTrack(0)->getTrackTime() != 0.5f ||
        !after.getTrack(1) || after.getTrack(1)->getTrackTime() != 0.8f)
        return 1;
    dmSpine::UpdatePlayback(after, 0.01f);
    after.apply(restored);
    dmSpine::UpdatePlayback(after, 0.01f);
    after.apply(restored);
    if (events.size() == 5 && events[0] == 1 && events[1] == 2 &&
        events[2] == 1 && events[3] == 2 && events[4] == 3)
        return 0;
    fprintf(stderr, "Expected two events from the first seek and three from the second, got %zu\n", events.size());
    return 1;
}

static void KeyTranslation(Animation& animation, float value)
{
    Array<int> bones;
    bones.add(0);
    Array<Timeline*> timelines;
    TranslateXTimeline* x = new TranslateXTimeline(1, 0, 0);
    x->setFrame(0, 0, value);
    timelines.add(x);
    animation.setTimelines(timelines, bones);
    animation.setDuration(2);
}

static int TestReloadFade()
{
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton original(data);
    Animation a("a"), b("b");
    KeyTranslation(a, 0);
    KeyTranslation(b, 100);
    AnimationStateData settings(data);
    AnimationState before(settings);
    before.setAnimation(0, a, true);
    before.apply(original);
    before.setAnimation(0, b, true).setMixDuration(1);
    dmSpine::UpdatePlayback(before, 0.5f);
    before.apply(original);
    for (int pass = 0; pass < 3; ++pass)
    {
        // Interrupt the fade by playing the current animation again.
        if (pass == 1)
        {
            before.setAnimation(0, b, true).setMixDuration(1);
            dmSpine::UpdatePlayback(before, 0.125f);
            before.apply(original);
        }
        // Start another fade and reload before its first update. The previous
        // mix must still be visible on the freshly created skeleton.
        if (pass == 2)
            before.setAnimation(0, a, true).setMixDuration(1);
        Skeleton restored(data);
        AnimationState after(settings);
        auto find = [&](uint64_t id) { return id == 'a' ? &a : &b; };
        TrackEntry* current = ReloadTrack(after, restored, before.getTracks()[0], find);
        if (!current || !current->getMixingFrom() || (pass && !current->getMixingFrom()->getMixingFrom()))
        {
            fprintf(stderr, "Lost mixing chain on reload\n");
            return 1;
        }
        if (current != after.getTracks()[0] || current->wasApplied() != before.getTracks()[0]->wasApplied() ||
            restored.getRootBone()->getPose().getX() != original.getRootBone()->getPose().getX())
        {
            fprintf(stderr, "Reload changed the current entry or visible crossfade pose on pass %d\n", pass);
            return 1;
        }
        dmSpine::UpdatePlayback(before, 0.01f);
        before.apply(original);
        dmSpine::UpdatePlayback(after, 0.01f);
        after.apply(restored);
        float expected = original.getRootBone()->getPose().getX();
        float actual = restored.getRootBone()->getPose().getX();
        if (expected != actual || (!pass && expected != 51))
        {
            fprintf(stderr, "Reloaded crossfade expected %g, got %g\n", expected, actual);
            return 1;
        }
    }
    return 0;
}

static void KeyRotation(Animation& animation, float start, float end)
{
    Array<int> bones;
    bones.add(0);
    Array<Timeline*> timelines;
    RotateTimeline* key = new RotateTimeline(2, 0, 0);
    key->setFrame(0, 0, start);
    key->setFrame(1, 1, end);
    key->setLinear(0);
    timelines.add(key);
    animation.setTimelines(timelines, bones);
    animation.setDuration(1);
}

// Compare the visible pose on the reload frame and every subsequent sample.
// Matching just the next frame would miss a seek consumed during restoration.
static int ComparePlayback(const char* name, AnimationState& before, Skeleton& original,
                           AnimationState& after, Skeleton& restored)
{
    Array<int> expected, actual;
    before.setListener(RecordEvent, &expected);
    after.setListener(RecordEvent, &actual);
    for (int i = 0; i <= 45; ++i)
    {
        if (i)
        {
            dmSpine::UpdatePlayback(before, 1.0f / 60);
            before.apply(original);
            dmSpine::UpdatePlayback(after, 1.0f / 60);
            after.apply(restored);
        }
        BonePose& a = original.getRootBone()->getPose();
        BonePose& b = restored.getRootBone()->getPose();
        if (fabsf(a.getRotation() - b.getRotation()) > 0.001f || fabsf(a.getX() - b.getX()) > 0.001f ||
            !(expected == actual))
        {
            fprintf(stderr, "%s frame %d: expected (x=%g, rotation=%g, events=%zu), got (%g, %g, %zu)\n",
                    name, i, a.getX(), a.getRotation(), expected.size(), b.getX(), b.getRotation(), actual.size());
            return 1;
        }
    }
    return 0;
}

// Use Spine's first sample at the restored cursor as the reference for
// ambiguous rotations. Only the pre-reload state sees the earlier frames.
static int TestWeightedRotation(bool layered, bool reverse, int frames)
{
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton original(data), restored(data), fresh(data);
    Animation base("base"), x("x"), turn("turn");
    KeyRotation(base, 0, -60);
    KeyTranslation(x, 0);
    KeyRotation(turn, reverse ? 220 : 160, layered || reverse ? 160 : 220);
    AnimationStateData settings(data);
    AnimationState before(settings), after(settings), reference(settings);
    auto start = [&](AnimationState& state, Skeleton& skeleton) {
        if (layered)
        {
            state.setAnimation(0, base, false);
            state.setAnimation(1, x, true);
            state.apply(skeleton);
            state.setAnimation(1, turn, false).setMixDuration(1);
        }
        else
        {
            TrackEntry& entry = state.setAnimation(0, turn, false);
            entry.setReverse(reverse);
            entry.setAlpha(0.5f);
        }
    };
    start(before, original);
    const int count = layered ? 2 : 1;
    for (int i = 0; i < frames; ++i)
    {
        dmSpine::UpdatePlayback(before, 1.0f / 60);
        before.apply(original);
    }
    start(reference, fresh);
    reference.update(before.getTrack(0)->getTrackTime());
    reference.apply(fresh);
    dmSpine::AnimationReload reload;
    for (int t = 0; t < count; ++t)
    {
        TrackEntry* entry = before.getTrack(t);
        reload.Capture(entry, AnimationId);
    }
    auto find = [&](int, uint64_t id) { return id == 'b' ? &base : id == 'x' ? &x : &turn; };
    reload.Restore(after, find, [&]() { after.apply(restored); });
    return ComparePlayback(layered ? "Moving base" : reverse ? "Reverse alpha" : "Partial alpha",
                           reference, fresh, after, restored);
}

// The previous entry still supplies the visible pose when a new fade is pending.
static int TestSeekThenFade(bool backwards)
{
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton original(data), restored(data);
    EventData event("step");
    Animation a("a"), b("b");
    Array<int> bones;
    bones.add(0);
    Array<Timeline*> timelines;
    TranslateXTimeline* x = new TranslateXTimeline(2, 0, 0);
    x->setFrame(0, 0, 0);
    x->setFrame(1, 1, 100);
    x->setLinear(0);
    timelines.add(x);
    EventTimeline* step = new EventTimeline(1);
    step->setFrame(0, *new Event(0.5f, event));
    timelines.add(step);
    a.setTimelines(timelines, bones);
    a.setDuration(1);
    KeyTranslation(b, 0);
    AnimationStateData settings(data);
    AnimationState before(settings), after(settings);
    TrackEntry& outgoing = before.setAnimation(0, a, true);
    outgoing.setEventThreshold(1);
    dmSpine::UpdatePlayback(before, backwards ? 0.75f : 0.25f);
    before.apply(original);
    dmSpine::SeekTrack(outgoing, 0.4f);
    dmSpine::SeekTrack(outgoing, backwards ? 0.25f : 0.75f);
    TrackEntry& incoming = before.setAnimation(0, b, false);
    incoming.setMixDuration(1);
    auto find = [&](uint64_t id) { return id == 'a' ? &a : &b; };
    Skeleton intermediate(data);
    AnimationState reloaded(settings);
    TrackEntry* head = ReloadTrack(reloaded, intermediate, &incoming, find);
    if (!head || !head->getMixingFrom() || head->getMixingFrom()->getTrackTime() != outgoing.getTrackTime() ||
        original.getRootBone()->getPose().getX() != intermediate.getRootBone()->getPose().getX())
    {
        fprintf(stderr, "Reload lost the outgoing pose or its requested cursor\n");
        return 1;
    }
    ReloadTrack(after, restored, head, find);
    return ComparePlayback(backwards ? "Rewind then fade" : "Seek then fade", before, original, after, restored);
}

// A pooled entry must not inherit the previous animation's pending seek.
static int TestEntryReuse()
{
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton skeleton(data);
    Animation a("a");
    KeyRotation(a, 0, 90);
    AnimationStateData settings(data);
    AnimationState state(settings);
    for (int i = 0; i < 32; ++i)
    {
        TrackEntry& entry = state.setAnimation(0, a, false);
        if (dmSpine::FindPendingSeek(entry))
            return 1;
        dmSpine::UpdatePlayback(state, 0.1f);
        state.apply(skeleton);
        if (dmSpine::FindPendingSeek(entry))
            return 1;
        dmSpine::SeekTrack(entry, 0.6f);
        if (!dmSpine::FindPendingSeek(entry))
            return 1;
        state.clearTrack(0);
    }
    return 0;
}

// On reload Spine picks a fresh rotation direction at the current cursor.
// Compare with a single SDK sample, including when a fade crosses 180 degrees.
static int TestReloadRotation(float startAngle, float endAngle)
{
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton original(data), restored(data), fresh(data);
    Animation a("a"), b("b");
    KeyRotation(a, 0, 0);
    KeyRotation(b, startAngle, endAngle);
    AnimationStateData settings(data);
    AnimationState before(settings), after(settings), reference(settings);
    before.setAnimation(0, a, true);
    before.apply(original);
    TrackEntry& entry = before.setAnimation(0, b, false);
    entry.setMixDuration(1);
    for (int i = 0; i < 30; ++i)
    {
        dmSpine::UpdatePlayback(before, 1.0f / 60);
        before.apply(original);
    }

    if (before.getRendererObject() || entry.getRendererObject() || entry.getMixingFrom()->getRendererObject())
    {
        fprintf(stderr, "Ordinary crossfades should not allocate reload data\n");
        return 1;
    }

    reference.setAnimation(0, a, true);
    reference.apply(fresh);
    reference.setAnimation(0, b, false).setMixDuration(1);
    reference.update(entry.getTrackTime());
    reference.apply(fresh);
    ReloadTrack(after, restored, &entry, [&](uint64_t id) { return id == 'a' ? &a : &b; });
    return ComparePlayback("Fresh rotation direction", reference, fresh, after, restored);
}

// These poses depend on the current tracks alone. Replaying earlier cursor
// values with the current layers and direction can turn the bone by 180°.
enum RotationScenario { FAST_TURN, LATE_BASE, PING_PONG };

static int TestReloadCurrentPose(RotationScenario scenario)
{
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    Skeleton original(data), restored(data);
    Animation base("base"), turn("turn");
    KeyRotation(base, -175, -175);
    const bool late_base = scenario == LATE_BASE;
    const bool ping_pong = scenario == PING_PONG;
    if (late_base)
        KeyRotation(turn, 0, 90);
    else if (ping_pong)
        KeyRotation(turn, 160, 220);
    else
        KeyRotation(turn, 120, -120);

    AnimationStateData settings(data);
    AnimationState before(settings), after(settings);
    TrackEntry& entry = before.setAnimation(late_base ? 1 : 0, turn, ping_pong);
    entry.setAlpha(0.5f);
    if (ping_pong)
    {
        before.setListener([](AnimationState*, EventType type, TrackEntry* current, Event*, void*) {
            if (type == EventType_Complete)
                current->setReverse(!current->getReverse());
        }, 0);
    }
    else if (!late_base)
        entry.setTimeScale(5);

    int frames = late_base ? 4 : ping_pong ? 101 : 45;
    for (int frame = 1; frame <= frames; ++frame)
    {
        if (late_base && frame == 4)
            before.setAnimation(0, base, false);
        dmSpine::UpdatePlayback(before, 1.0f / 60);
        before.apply(original);
    }

    dmSpine::AnimationReload reload;
    reload.Capture(before.getTrack(0), AnimationId);
    reload.Capture(before.getTrack(1), AnimationId);
    auto find = [&](int, uint64_t id) { return id == 'b' ? &base : &turn; };
    reload.Restore(after, find, [&]() { after.apply(restored); });
    float expected = original.getRootBone()->getPose().getRotation();
    float actual = restored.getRootBone()->getPose().getRotation();
    if (fabsf(actual - expected) < 0.001f)
        return 0;
    fprintf(stderr, "%s: expected %g degrees after reload, got %g\n",
            late_base ? "Late base" : ping_pong ? "Ping-pong" : "Fast turn", expected, actual);
    return 1;
}

int main()
{
    int failures = TestReverseEvents();
    failures += TestReloadEvents();
    failures += TestReloadPendingSeek();
    failures += TestReloadFade();
    failures += TestEntryReuse();
    failures += TestSeekThenFade(false);
    failures += TestSeekThenFade(true);
    // Probe the start, middle and end of a fade, then the held pose.
    const int reloadFrames[] = {1, 8, 9, 30, 59, 75};
    for (int frames : reloadFrames)
    {
        failures += TestWeightedRotation(false, false, frames);
        failures += TestWeightedRotation(false, true, frames);
        failures += TestWeightedRotation(true, false, frames);
    }
    failures += TestReloadRotation(160, 220);
    failures += TestReloadRotation(-160, -220);
    failures += TestReloadRotation(-20, 430);
    failures += TestReloadCurrentPose(FAST_TURN);
    failures += TestReloadCurrentPose(LATE_BASE);
    failures += TestReloadCurrentPose(PING_PONG);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
