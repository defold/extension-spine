// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#pragma once

#include <assert.h>
#include <dmsdk/dlib/log.h>
#include <dmsdk/script/script.h>

#include "res_spine_scene.h"
#include "spine_animation_reload.h"

namespace dmSpine
{
    // Belongs to the component/node, independent of the current scene generation.
    // Lua can replace a track or the entire scene during its own callback.
    class TrackCallbacks
    {
        dmArray<dmScript::LuaCallbackInfo*> m_Deferred;
        uint32_t m_Depth;

    public:
        TrackCallbacks() : m_Depth(0) {}
        ~TrackCallbacks() { assert(!m_Depth && m_Deferred.Empty()); }

        void Begin() { ++m_Depth; }

        void End()
        {
            assert(m_Depth);
            if (--m_Depth)
                return;
            for (uint32_t i = 0; i < m_Deferred.Size(); ++i)
                dmScript::DestroyCallback(m_Deferred[i]);
            m_Deferred.SetSize(0);
        }

        void Release(dmScript::LuaCallbackInfo*& callback)
        {
            if (!callback)
                return;
            dmScript::LuaCallbackInfo* previous = callback;
            callback = 0;
            if (m_Depth)
            {
                if (m_Deferred.Full())
                    m_Deferred.OffsetCapacity(4);
                m_Deferred.Push(previous);
            }
            else
                dmScript::DestroyCallback(previous);
        }
    };

    // Move the existing bindings out before destroying the old scene. Keep
    // the GO listener URL and GUI playback mode in their original track types.
    template <typename Track>
    class TrackReload
    {
        SpineSceneInstance& m_Instance;
        dmArray<Track>& m_Live;
        TrackCallbacks& m_Callbacks;
        dmArray<Track> m_Saved;
        AnimationReload m_Animations;
        float m_TimeScale;

    public:
        TrackReload(SpineSceneInstance& instance, dmArray<Track>& live, TrackCallbacks& callbacks)
        : m_Instance(instance), m_Live(live), m_Callbacks(callbacks)
        , m_TimeScale(instance.m_AnimationStateInstance ? instance.m_AnimationStateInstance->getTimeScale() : 1.0f)
        {
            m_Saved.Swap(live);
            for (uint32_t i = 0; i < m_Saved.Size(); ++i)
            {
                Track& track = m_Saved[i];
                m_Animations.Capture(track.m_AnimationInstance, dmHashString64);
                track.m_QueuedEntry = instance.GetQueuedEntry(track);
                track.m_AnimationInstance = 0;
            }
        }

        ~TrackReload()
        {
            // Setup can fail before the bindings have been returned.
            for (uint32_t i = 0; i < m_Saved.Size(); ++i)
                m_Callbacks.Release(m_Saved[i].m_CallbackInfo);
        }

        template <typename ApplyPose>
        void Restore(spine::AnimationStateListener listener, void* owner, ApplyPose apply_pose)
        {
            spine::AnimationState& state = *m_Instance.m_AnimationStateInstance;
            SpineSceneData& data = *m_Instance.m_SceneData;
            auto find = [&](int track, dmhash_t id) -> spine::Animation* {
                uint32_t* index = data.m_AnimationNameToIndex.Get(id);
                spine::Array<spine::Animation*>& animations = data.m_Skeleton->getAnimations();
                if (index && *index < animations.size())
                    return animations[*index];
                dmLogWarning("Spine animation '%s' on track %d no longer exists after reload", dmHashReverseSafe64(id), track + 1);
                return 0;
            };
            state.setTimeScale(m_TimeScale);
            m_Animations.Restore(state, *m_Instance.m_SkeletonInstance, find, apply_pose);
            for (uint32_t i = 0; i < m_Saved.Size(); ++i)
            {
                Track& track = m_Saved[i];
                track.m_AnimationInstance = state.getTrack(i);
                if (!track.m_AnimationInstance)
                {
                    m_Callbacks.Release(track.m_CallbackInfo);
                    track = Track();
                }
            }
            assert(m_Live.Empty());
            m_Saved.Swap(m_Live);
            state.setListener(listener, owner);
        }
    };
}
