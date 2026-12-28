// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#pragma once

#include <math.h>
#include <stdint.h>
#include <spine/Animation.h>
#include <spine/AnimationState.h>
#include <spine/MathUtil.h>
#include <spine/RotateTimeline.h>
#include <spine/Skeleton.h>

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

    // A track can have a pending head, an outgoing entry with a seek, and
    // older contributors. Keep the last sample with the entry through fades.
    // Spine clears its renderer object on both disposal and pool reuse.
    struct EntryPlayback
    {
        struct Sample
        {
            float m_Time;
            float m_MixTime;
        };

        enum { MAX_SAMPLES = 8 };
        Sample   m_Samples[MAX_SAMPLES];
        uint32_t m_First;
        uint32_t m_Count;
        uint32_t m_Stride;
        uint32_t m_UntilNext;
        float    m_AppliedTime;

        static void Destroy(void* data) { delete (EntryPlayback*)data; }

        static EntryPlayback* Get(spine::TrackEntry& entry)
        {
            return (EntryPlayback*)entry.getRendererObject();
        }

        static EntryPlayback& Ensure(spine::TrackEntry& entry)
        {
            EntryPlayback* playback = Get(entry);
            if (!playback)
            {
                playback = new EntryPlayback();
                playback->m_AppliedTime = entry.getTrackTime();
                entry.setRendererObject(playback, Destroy);
            }
            return *playback;
        }

        // Keep real samples, including the first one which selects rotation
        // direction. Thin the history in place for long fades or looping clips.
        void Record(spine::TrackEntry& entry, uint32_t previous, bool changed)
        {
            // New layers join the same sampling schedule as the older ones.
            if (!previous || !m_Count || (entry.getMixingTo() && !entry.getMixingTo()->wasApplied()))
                m_First = m_Count = previous;
            if (changed || !m_Stride)
            {
                m_Stride = 1;
                m_UntilNext = 0;
            }
            m_AppliedTime = entry.getTrackTime();
            if (m_UntilNext)
            {
                --m_UntilNext;
                return;
            }
            if (m_Count == MAX_SAMPLES)
            {
                m_Count /= 2;
                for (uint32_t i = 1; i < m_Count; ++i)
                    m_Samples[i] = m_Samples[i * 2];
                m_First = (m_First + 1) / 2;
                if (m_Stride < (1u << 30))
                    m_Stride *= 2;
            }
            m_Samples[m_Count++] = {m_AppliedTime, entry.getMixTime()};
            m_UntilNext = m_Stride - 1;
        }
    };

    static inline void SeekTrack(spine::TrackEntry& entry, float time)
    {
        // A second seek before apply must still start at the last visible pose.
        if (entry.wasApplied())
            EntryPlayback::Ensure(entry);
        entry.setTrackTime(time);
    }

    static inline bool HasPartialWeight(spine::TrackEntry& entry)
    {
        return entry.getAlpha() != 1.0f ||
               (entry.getMixingFrom() && entry.getMixTime() < entry.getMixDuration());
    }

    // Sample all layers together. Even a full-weight base can determine which
    // way a partially weighted upper layer turns. Ordinary playback needs no
    // extra storage. Record before apply, since callbacks may seek or reload.
    static inline void UpdatePlayback(spine::AnimationState& state, float dt)
    {
        state.update(dt);
        spine::Array<spine::TrackEntry*>& tracks = state.getTracks();
        bool weighted = false;
        bool changed = false;
        uint32_t previous = 0;
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            spine::TrackEntry* entry = tracks[i];
            if (!entry)
                continue;
            const bool partial = HasPartialWeight(*entry);
            weighted |= partial;
            EntryPlayback* playback = EntryPlayback::Get(*entry);
            if (!playback || !playback->m_Count)
                changed = true;
            else if (partial)
                previous = playback->m_Count;
        }

        for (size_t i = 0; i < tracks.size(); ++i)
        {
            for (spine::TrackEntry* entry = tracks[i]; entry; entry = entry->getMixingFrom())
            {
                if (weighted)
                    EntryPlayback::Ensure(*entry).Record(*entry, previous, changed || !previous);
                else if (EntryPlayback* playback = EntryPlayback::Get(*entry))
                {
                    // Scrubbing can set the cursor every frame. Reuse this
                    // entry's allocation until Spine recycles it.
                    playback->m_Count = 0;
                    playback->m_AppliedTime = entry->getTrackTime();
                }
            }
        }
    }

    struct ReloadTrackRange
    {
        size_t m_FirstEntry;
        size_t m_EntryCount;
        int    m_TrackIndex;
    };

    struct ReloadTrackEntryState
    {
        EntryPlayback m_Playback;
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
        ReloadTrackEntryState state = {};
        if (EntryPlayback* playback = EntryPlayback::Get(*entry))
            state.m_Playback = *playback;
        else
            state.m_Playback.m_AppliedTime = entry->getTrackTime();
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
        const EntryPlayback& saved = state.m_Playback;
        entry.setTrackTime(saved.m_AppliedTime * range_scale);
        if (saved.m_Count || saved.m_AppliedTime != state.m_TrackTime)
        {
            EntryPlayback& playback = EntryPlayback::Ensure(entry);
            playback = saved;
            playback.m_AppliedTime *= range_scale;
            for (uint32_t i = playback.m_First; i < playback.m_Count; ++i)
                playback.m_Samples[i].m_Time *= range_scale;
        }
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

    static inline bool MixesRotation(spine::TrackEntry& entry)
    {
        if (entry.getAdditive() || entry.getShortestRotation())
            return false;
        spine::Array<spine::Timeline*>& timelines = entry.getAnimation().getTimelines();
        for (size_t i = 0; i < timelines.size(); ++i)
            if (timelines[i]->getRTTI().isExactly(spine::RotateTimeline::rtti))
                return true;
        return false;
    }

    // Replay the sampled layers in lockstep. A full-weight lower track can
    // change the direction chosen by a weighted rotation on an upper track.
    static inline void RestoreReloadRotations(spine::AnimationState& state, spine::Skeleton& skeleton)
    {
        struct Layer
        {
            spine::TrackEntry* m_Entry;
            EntryPlayback* m_Playback;
            float m_MixTime;
        };
        spine::Array<Layer> layers;
        uint32_t steps = 0;
        spine::Array<spine::TrackEntry*>& tracks = state.getTracks();
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            for (spine::TrackEntry* entry = tracks[i]; entry; entry = entry->getMixingFrom())
            {
                EntryPlayback* history = EntryPlayback::Get(*entry);
                if (!history || !history->m_Count)
                    continue;
                layers.add({entry, history, entry->getMixTime()});
                if ((entry->getMixingTo() || HasPartialWeight(*entry)) && MixesRotation(*entry))
                    steps = history->m_Count;
            }
        }
        if (!steps)
            return;

        spine::Skeleton sample(skeleton.getData());
        sample.setSkin(skeleton.getSkin());
        for (uint32_t step = 0; step <= steps; ++step)
        {
            for (size_t i = 0; i < layers.size(); ++i)
            {
                const Layer& layer = layers[i];
                const EntryPlayback& history = *layer.m_Playback;
                spine::TrackEntry& entry = *layer.m_Entry;
                if (step == history.m_First)
                    entry.resetRotationDirections();
                if (step < steps && step >= history.m_First && step < history.m_Count)
                {
                    entry.setTrackTime(history.m_Samples[step].m_Time);
                    entry.setMixTime(history.m_Samples[step].m_MixTime);
                }
                else
                {
                    entry.setTrackTime(history.m_AppliedTime);
                    entry.setMixTime(layer.m_MixTime);
                }
                entry.markApplied();
            }
            if (step < steps)
            {
                sample.setupPose();
                state.apply(sample);
            }
        }
    }

    struct PendingSeek
    {
        spine::TrackEntry* m_Entry;
        float m_Time;
    };

    // Consume the chain oldest first. A new crossfade can have a pending
    // head above the pose still on screen. Leave pending entries in the
    // range until after the silent apply.
    template <typename FindAnimation>
    static inline void RestoreReloadTrack(spine::AnimationState& state, ReloadTrackRange& range,
                                          const spine::Array<ReloadTrackEntryState>& entries,
                                          spine::Array<PendingSeek>& seeks, bool applied_only, FindAnimation find)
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
        void Restore(spine::AnimationState& state, spine::Skeleton& skeleton, FindAnimation find, ApplyPose apply_pose)
        {
            spine::Array<PendingSeek> seeks;
            state.setListener(IgnoreEvent, 0);
            for (size_t i = 0; i < m_Tracks.size(); ++i)
                RestoreReloadTrack(state, m_Tracks[i], m_Entries, seeks, true, find);
            RestoreReloadRotations(state, skeleton);
            apply_pose();
            // The sampled entry may be outgoing by now. Publish its requested
            // cursor only after restoring the last pose and its event cursor.
            for (size_t i = 0; i < seeks.size(); ++i)
                seeks[i].m_Entry->setTrackTime(seeks[i].m_Time);
            for (size_t i = 0; i < m_Tracks.size(); ++i)
                RestoreReloadTrack(state, m_Tracks[i], m_Entries, seeks, false, find);
        }
    };
}
