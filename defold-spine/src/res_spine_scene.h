#ifndef DM_RES_SPINE_SCENE_H
#define DM_RES_SPINE_SCENE_H

#include <dmsdk/dlib/array.h>
#include <dmsdk/dlib/hashtable.h>
#include <dmsdk/resource/resource.h>
#include <common/region_quads.h>

#include <spine/Attachment.h>
#include <spine/AnimationState.h>
#include <spine/AnimationStateData.h>
#include <spine/Atlas.h>
#include <spine/SkeletonData.h>

#include "spine_skin.h"

namespace spine
{
    class Skeleton;
}

namespace dmGameSystemDDF
{
    struct SpineSceneDesc;
}

namespace dmGameSystem
{
    struct TextureSetResource;
}

namespace dmSpine
{
    class DefoldAtlasAttachmentLoader;
    struct SkeletonStorage;

    // One immutable generation of a Spine scene. Runtime Skeleton and
    // AnimationState instances retain the generation they were created from,
    // so a resource reload can publish new data without invalidating them.
    struct SpineSceneData
    {
        dmResource::HFactory                m_Factory;
        uint32_t                            m_RefCount;
        uint32_t                            m_Generation;
        dmGameSystemDDF::SpineSceneDesc*    m_Ddf;
        dmGameSystem::TextureSetResource*   m_TextureSet;   // The atlas
        spine::AtlasRegion*                 m_Regions;      // Maps 1:1 with the atlas animations array
        spine::SkeletonData*                m_Skeleton;     // the .spinejson or .skel file
        spine::AnimationStateData*          m_AnimationStateData;
        DefoldAtlasAttachmentLoader*        m_AttachmentLoader;
        RegionQuads                         m_RegionQuads;
        dmHashTable64<uint32_t>             m_AnimationNameToIndex;
        dmHashTable64<uint32_t>             m_SkinNameToIndex;
        dmHashTable64<uint32_t>             m_SlotNameToIndex;
        dmHashTable64<uint32_t>             m_IKNameToIndex;
        dmHashTable64<const char*>          m_AttachmentHashToName; // makes it easy for us to do a reverse hash for attachments
        dmArray<char*>                      m_AttachmentNames;      // stable copies; Spine skins can remove their attachment map entries at runtime
        spine::Array<spine::Attachment*>    m_RetainedAttachments; // displaced originals referenced by timelines, meshes or slot poses

        SpineSceneData();
    };

    // A skeleton and its animation state share one reference to a scene generation.
    struct SpineSceneInstance
    {
        SpineSceneData*        m_SceneData;
        spine::Skeleton*       m_SkeletonInstance;
        SkeletonStorage*       m_SkeletonStorage;
        spine::AnimationState* m_AnimationStateInstance;
        WornSkin               m_Skin;
        SpineSceneInstance*    m_DeferredRelease;

        SpineSceneInstance();
        void ReleaseInstance();

        // A Lua callback can replace the scene while Spine is still delivering
        // events. Keep the original entries alive only until this queue drains.
        template <typename Track>
        void ApplyAnimationState(dmArray<Track>& tracks)
        {
            SpineSceneInstance deferred;
            m_DeferredRelease = &deferred;
            m_AnimationStateInstance->apply(*m_SkeletonInstance);
            m_DeferredRelease = 0;
            if (deferred.m_AnimationStateInstance)
            {
                for (uint32_t i = 0; i < tracks.Size(); ++i)
                    tracks[i].m_QueuedEntry = 0;
                deferred.ReleaseInstance();
            }
        }

        template <typename Track>
        spine::TrackEntry* GetQueuedEntry(const Track& track) const
        {
            // A second reload from the same queue must keep the original source.
            return m_DeferredRelease ? track.m_AnimationInstance : track.m_QueuedEntry;
        }
    };

    // The resource pointer is stable across recreates. Only m_Data changes.
    struct SpineSceneResource
    {
        SpineSceneData* m_Data;

        SpineSceneResource() : m_Data(0) {}
    };

    SpineSceneData* RetainSceneData(SpineSceneResource* resource);
    void RetainSceneData(SpineSceneData* data);
    void ReleaseSceneData(SpineSceneData* data);
}

#endif // DM_RES_SPINE_SCENE_H
