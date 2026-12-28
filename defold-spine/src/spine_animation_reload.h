// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#pragma once

#include <math.h>
#include <stdint.h>
#include <spine/Animation.h>
#include <spine/AnimationState.h>
#include <spine/MathUtil.h>

namespace dmSpine
{
    // One contiguous range per track. Only values and animation IDs survive
    // destruction of the scene generation, never pointers to its animations.
    struct ReloadTrackRange
    {
        size_t m_FirstEntry;
        size_t m_EntryCount;
    };

    struct ReloadTrackEntryState
    {
        uint64_t m_AnimationId;
        float    m_AnimationDuration;
        float    m_AnimationStart;
        float    m_AnimationEnd;
        float    m_TrackTime;
        float    m_TrackEnd;
        float    m_TimeScale;
        float    m_Delay;
        float    m_Alpha;
        float    m_MixTime;
        float    m_MixDuration;
        float    m_EventThreshold;
        float    m_MixAttachmentThreshold;
        float    m_AlphaAttachmentThreshold;
        float    m_MixDrawOrderThreshold;
        spine::TrackEntry::MixFromOverride m_MixFromOverride;
        bool     m_WasApplied;
        bool     m_Loop;
        bool     m_Additive;
        bool     m_Reverse;
        bool     m_ShortestRotation;
    };

    static inline ReloadTrackEntryState CaptureReloadTrackEntry(spine::TrackEntry* entry, uint64_t id)
    {
        ReloadTrackEntryState state;
        state.m_AnimationId = id;
        state.m_AnimationDuration = entry->getAnimation().getDuration();
        state.m_AnimationStart = entry->getAnimationStart();
        state.m_AnimationEnd = entry->getAnimationEnd();
        state.m_WasApplied = entry->wasApplied();
        state.m_TrackTime = entry->getTrackTime();
        state.m_TrackEnd = entry->getTrackEnd();
        state.m_TimeScale = entry->getTimeScale();
        state.m_Delay = entry->getDelay();
        state.m_Alpha = entry->getAlpha();
        state.m_MixTime = entry->getMixTime();
        state.m_MixDuration = entry->getMixDuration();
        state.m_EventThreshold = entry->getEventThreshold();
        state.m_MixAttachmentThreshold = entry->getMixAttachmentThreshold();
        state.m_AlphaAttachmentThreshold = entry->getAlphaAttachmentThreshold();
        state.m_MixDrawOrderThreshold = entry->getMixDrawOrderThreshold();
        state.m_Loop = entry->getLoop();
        state.m_Additive = entry->getAdditive();
        state.m_MixFromOverride = entry->getMixFromOverride();
        state.m_Reverse = entry->getReverse();
        state.m_ShortestRotation = entry->getShortestRotation();
        return state;
    }

    static inline void RestoreReloadTrackEntry(spine::TrackEntry& entry, const ReloadTrackEntryState& state)
    {
        const float new_animation_duration = entry.getAnimation().getDuration();
        const bool custom_range = fabsf(state.m_AnimationStart) > 0.00001f ||
                                  fabsf(state.m_AnimationEnd - state.m_AnimationDuration) > 0.00001f;
        if (custom_range && state.m_AnimationDuration > 0.0f)
        {
            float scale = new_animation_duration / state.m_AnimationDuration;
            float start = spine::MathUtil::clamp(state.m_AnimationStart * scale, 0.0f, new_animation_duration);
            float end = spine::MathUtil::clamp(state.m_AnimationEnd * scale, start, new_animation_duration);
            entry.setAnimationStart(start);
            entry.setAnimationEnd(end);
        }

        const float old_range = state.m_AnimationEnd - state.m_AnimationStart;
        const float new_range = entry.getAnimationEnd() - entry.getAnimationStart();
        const float range_scale = old_range > 0.0f ? new_range / old_range : 1.0f;

        entry.setAdditive(state.m_Additive);
        entry.setMixFromOverride(state.m_MixFromOverride);
        entry.setReverse(state.m_Reverse);
        entry.setShortestRotation(state.m_ShortestRotation);
        entry.setDelay(state.m_Delay);
        entry.setTrackTime(state.m_TrackTime * range_scale);
        entry.setTrackEnd(state.m_TrackEnd);
        entry.setTimeScale(state.m_TimeScale);
        entry.setAlpha(state.m_Alpha);
        entry.setMixDuration(state.m_MixDuration);
        entry.setMixTime(state.m_MixTime);
        entry.setEventThreshold(state.m_EventThreshold);
        entry.setMixAttachmentThreshold(state.m_MixAttachmentThreshold);
        entry.setAlphaAttachmentThreshold(state.m_AlphaAttachmentThreshold);
        entry.setMixDrawOrderThreshold(state.m_MixDrawOrderThreshold);

        // setAnimation drops a same-animation predecessor that was never applied.
        // Leave genuinely new entries untouched so their first events still fire.
        if (state.m_WasApplied)
            entry.markApplied();
    }

    template <typename Hash>
    static inline ReloadTrackRange CaptureReloadTrack(spine::TrackEntry* current, spine::Array<ReloadTrackEntryState>& entries, Hash hash)
    {
        ReloadTrackRange range = {entries.size(), 0};
        for (spine::TrackEntry* entry = current; entry; entry = entry->getMixingFrom())
        {
            entries.add(CaptureReloadTrackEntry(entry, hash(entry->getAnimation().getName().buffer())));
            ++range.m_EntryCount;
        }
        return range;
    }

    template <typename FindAnimation>
    static inline spine::TrackEntry* RestoreReloadTrack(spine::AnimationState& state, uint32_t index, ReloadTrackRange range,
                                                       const spine::Array<ReloadTrackEntryState>& entries, FindAnimation find)
    {
        if (!range.m_EntryCount)
            return 0;
        // A missing current animation drops the track. Missing outgoing
        // animations can be skipped while rebuilding the chain oldest first.
        spine::Animation* current = find(entries[range.m_FirstEntry].m_AnimationId);
        if (!current)
            return 0;
        spine::TrackEntry* entry = 0;
        for (size_t i = range.m_EntryCount; i > 0; --i)
        {
            const ReloadTrackEntryState& saved = entries[range.m_FirstEntry + i - 1];
            spine::Animation* animation = i == 1 ? current : find(saved.m_AnimationId);
            if (!animation)
                continue;
            entry = &state.setAnimation(index, *animation, saved.m_Loop);
            RestoreReloadTrackEntry(*entry, saved);
        }
        return entry;
    }
}
