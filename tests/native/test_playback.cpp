// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

// c++ -std=c++11 -Idefold-spine/include tests/native/test_playback.cpp defold-spine/commonsrc/spine/*.cpp -o /tmp/test_spine_playback
// /tmp/test_spine_playback

#include <stdio.h>
#include <stdlib.h>
#include <spine/spine.h>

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
            before.update(dt);
            before.apply(skeleton);
        }
        Array<int> log;
        AnimationState after(settings);
        after.setListener(RecordEvent, &log);
        TrackEntry& restored = after.setAnimation(0, clip, entry.getLoop());
        restored.setTrackTime(entry.getTrackTime());
        if (entry.wasApplied())
            restored.markApplied();
        after.update(0.01f);
        after.apply(skeleton);
        if (dt ? log.size() != 0 : (log.size() != 1 || log[0] != 0))
        {
            fprintf(stderr, "Unexpected events on first update after reload at %g\n", entry.getTrackTime());
            return 1;
        }
        log.clear();
        after.update(0.11f);
        after.apply(skeleton);
        int next_event = entry.getAnimationTime() < 0.1f ? 1 : 2;
        if (log.size() != 1 || log[0] != next_event)
        {
            fprintf(stderr, "Lost next event after reload at %g\n", entry.getTrackTime());
            return 1;
        }
    }
    return 0;
}

int main()
{
    int failures = TestReverseEvents();
    failures += TestReloadEvents();
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
