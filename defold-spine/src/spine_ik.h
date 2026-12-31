// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

#pragma once

#include <dmsdk/dlib/log.h>
#include <spine/IkConstraint.h>
#include <spine/Skeleton.h>
#include "res_spine_scene.h"

namespace dmSpine
{
    static inline spine::IkConstraint* FindIKConstraint(SpineSceneInstance* instance, dmhash_t id)
    {
        if (!instance || !instance->m_SceneData || !instance->m_SkeletonInstance)
            return 0;
        uint32_t* index = instance->m_SceneData->m_IKNameToIndex.Get(id);
        spine::Array<spine::Constraint*>& constraints = instance->m_SkeletonInstance->getConstraints();
        if (!index || *index >= constraints.size())
            return 0;
        spine::Constraint* constraint = constraints[*index];
        if (!constraint || !constraint->getRTTI().instanceOf(spine::IkConstraint::rtti))
            return 0;
        return static_cast<spine::IkConstraint*>(constraint);
    }

    // One persistent binding per constraint. Its identity survives a reload,
    // while the cached constraint pointer belongs to the current skeleton.
    template <typename Target>
    static inline void BindIKTarget(dmArray<Target>& targets, const Target& target)
    {
        for (uint32_t i = 0; i < targets.Size(); ++i)
        {
            if (targets[i].m_ConstraintHash == target.m_ConstraintHash)
            {
                targets[i] = target;
                return;
            }
        }
        if (targets.Full())
            targets.OffsetCapacity(2);
        targets.Push(target);
    }

    template <typename Target>
    static inline bool RemoveIKTarget(dmArray<Target>& targets, dmhash_t id)
    {
        for (uint32_t i = 0; i < targets.Size(); ++i)
        {
            if (targets[i].m_ConstraintHash == id)
            {
                targets.EraseSwap(i);
                return true;
            }
        }
        return false;
    }

    template <typename Target>
    static inline void RebindIKTargets(SpineSceneInstance* instance, dmArray<Target>& targets)
    {
        for (uint32_t i = targets.Size(); i > 0; --i)
        {
            Target& target = targets[i - 1];
            target.m_Constraint = FindIKConstraint(instance, target.m_ConstraintHash);
            if (!target.m_Constraint)
            {
                dmLogWarning("Spine IK constraint '%s' no longer exists after scene reload",
                             dmHashReverseSafe64(target.m_ConstraintHash));
                targets.EraseSwap(i - 1);
            }
        }
    }
}
