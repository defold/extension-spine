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
    // Forward only notifications already queued for a surviving track. An old
    // entry's disposal must never clear the binding for the new generation.
    template <typename Track>
    static inline bool AcceptTrackEvent(const Track* track, spine::TrackEntry* entry, spine::EventType type)
    {
        if (!track || !track->m_AnimationInstance)
            return false;
        return track->m_AnimationInstance == entry ||
               (track->m_QueuedEntry == entry && (type == spine::EventType_Event || type == spine::EventType_Complete));
    }

    struct PendingSeek
    {
        spine::TrackEntry* m_Entry;
        float m_Time;
    };

    // Only an explicit seek can put the cursor ahead of the visible pose.
    // Keep the original time until the next update, even if the entry fades out.
    typedef spine::Array<PendingSeek> PendingSeeks;

    static inline PendingSeeks* GetPendingSeeks(spine::AnimationState& state)
    {
        return static_cast<PendingSeeks*>(state.getRendererObject());
    }

    static inline const PendingSeek* FindPendingSeek(spine::TrackEntry& entry)
    {
        // A cancelled entry may have been recycled before the next update.
        if (!entry.wasApplied())
            return 0;
        PendingSeeks* seeks = GetPendingSeeks(*entry.getAnimationState());
        for (size_t i = 0; seeks && i < seeks->size(); ++i)
            if ((*seeks)[i].m_Entry == &entry)
                return &(*seeks)[i];
        return 0;
    }

    static inline void SeekTrack(spine::TrackEntry& entry, float time)
    {
        if (entry.wasApplied() && !FindPendingSeek(entry))
        {
            spine::AnimationState& state = *entry.getAnimationState();
            PendingSeeks* seeks = GetPendingSeeks(state);
            if (!seeks)
            {
                seeks = new PendingSeeks();
                state.setRendererObject(seeks, [](void* data) { delete static_cast<PendingSeeks*>(data); });
            }
            seeks->add({&entry, entry.getTrackTime()});
        }
        entry.setTrackTime(time);
    }

    static inline void UpdatePlayback(spine::AnimationState& state, float dt)
    {
        if (PendingSeeks* seeks = GetPendingSeeks(state))
            seeks->clear();
        state.update(dt);
    }

    struct ReloadTrackRange
    {
        size_t m_FirstEntry;
        size_t m_EntryCount;
        int    m_TrackIndex;
    };

    struct ReloadTrackEntryState
    {
        uint64_t m_AnimationId;
        float    m_AnimationDuration;
        float    m_AnimationStart;
        float    m_AnimationEnd;
        float    m_TrackTime;
        float    m_AppliedTime;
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
        ReloadTrackEntryState state = {};
        state.m_AnimationId = id;
        state.m_AnimationDuration = entry->getAnimation().getDuration();
        state.m_AnimationStart = entry->getAnimationStart();
        state.m_AnimationEnd = entry->getAnimationEnd();
        state.m_WasApplied = entry->wasApplied();
        state.m_TrackTime = entry->getTrackTime();
        const PendingSeek* seek = FindPendingSeek(*entry);
        state.m_AppliedTime = seek ? seek->m_Time : state.m_TrackTime;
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

    static inline float RestoreReloadTrackEntry(spine::TrackEntry& entry, const ReloadTrackEntryState& state)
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
        entry.setTrackTime(state.m_AppliedTime * range_scale);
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
        return state.m_TrackTime * range_scale;
    }

    template <typename Hash>
    static inline ReloadTrackRange CaptureReloadTrack(spine::TrackEntry* current,
                                                     spine::Array<ReloadTrackEntryState>& entries, Hash hash)
    {
        ReloadTrackRange range = {entries.size(), 0, current->getTrackIndex()};
        for (spine::TrackEntry* entry = current; entry; entry = entry->getMixingFrom())
        {
            entries.add(CaptureReloadTrackEntry(entry, hash(entry->getAnimation().getName().buffer())));
            ++range.m_EntryCount;
        }
        return range;
    }

    // Consume the chain oldest first. A new crossfade can have a pending
    // head above the pose still on screen. Leave pending entries in the
    // range until after the silent apply.
    template <typename FindAnimation>
    static inline void RestoreReloadTrack(spine::AnimationState& state, ReloadTrackRange& range,
                                          const spine::Array<ReloadTrackEntryState>& entries,
                                          PendingSeeks& seeks, bool applied_only, FindAnimation find)
    {
        const int index = range.m_TrackIndex;
        size_t pending = 0;
        if (applied_only)
        {
            while (pending < range.m_EntryCount && !entries[range.m_FirstEntry + pending].m_WasApplied)
                ++pending;
        }
        if (pending == range.m_EntryCount)
            return;
        // A missing current animation drops the track. Missing outgoing
        // animations can be skipped while rebuilding the chain oldest first.
        spine::Animation* current = find(index, entries[range.m_FirstEntry].m_AnimationId);
        if (!current)
        {
            range.m_EntryCount = 0;
            return;
        }
        for (size_t i = range.m_EntryCount; i > pending; --i)
        {
            const ReloadTrackEntryState& saved = entries[range.m_FirstEntry + i - 1];
            spine::Animation* animation = i == 1 ? current : find(index, saved.m_AnimationId);
            if (!animation)
                continue;
            spine::TrackEntry& entry = state.setAnimation(index, *animation, saved.m_Loop);
            float requested = RestoreReloadTrackEntry(entry, saved);
            if (entry.getTrackTime() != requested)
                seeks.add({&entry, requested});
        }
        range.m_EntryCount = pending;
    }

    // One snapshot spans all tracks. Only the previously sampled entries may
    // participate in the silent apply, which also advances their event cursors.
    class AnimationReload
    {
        spine::Array<ReloadTrackRange> m_Tracks;
        spine::Array<ReloadTrackEntryState> m_Entries;

        static void IgnoreEvent(spine::AnimationState*, spine::EventType, spine::TrackEntry*, spine::Event*, void*) {}

    public:
        template <typename Hash>
        void Capture(spine::TrackEntry* entry, Hash hash)
        {
            if (entry)
                m_Tracks.add(CaptureReloadTrack(entry, m_Entries, hash));
        }

        template <typename FindAnimation, typename ApplyPose>
        void Restore(spine::AnimationState& state, FindAnimation find, ApplyPose apply_pose)
        {
            PendingSeeks seeks;
            state.setListener(IgnoreEvent, 0);
            for (size_t i = 0; i < m_Tracks.size(); ++i)
                RestoreReloadTrack(state, m_Tracks[i], m_Entries, seeks, true, find);
            // Let Spine choose rotation directions from the current pose.
            apply_pose();
            // The sampled entry may be outgoing by now. Publish its requested
            // cursor only after restoring the last pose and its event cursor.
            for (size_t i = 0; i < seeks.size(); ++i)
                SeekTrack(*seeks[i].m_Entry, seeks[i].m_Time);
            for (size_t i = 0; i < m_Tracks.size(); ++i)
                RestoreReloadTrack(state, m_Tracks[i], m_Entries, seeks, false, find);
        }
    };
}
