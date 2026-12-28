#include "spine_skin.h"
#include "res_spine_scene.h"
#include "spine_skin_utils.h"

namespace dmSpine
{
    struct ComposedSkin
    {
        spine::Skin         m_Skin;
        dmArray<dmhash_t>   m_SkinIds;

        ComposedSkin(const dmhash_t* ids, uint32_t count) : m_Skin("combined")
        {
            m_SkinIds.SetCapacity(count);
            m_SkinIds.PushArray(ids, count);
        }
    };

    static dmhash_t GetSkinId(dmhash_t skin_id)
    {
        static const dmhash_t EMPTY_NAME = dmHashString64("");
        return skin_id == EMPTY_NAME ? 0 : skin_id;
    }

    static void WearSkin(SpineSceneInstance* instance, spine::Skin* skin, const WornSkin& next)
    {
        // setSkin reads the previous skin when replacing slot attachments.
        instance->m_SkeletonInstance->setSkin(skin);
        instance->m_SkeletonInstance->setupPoseSlots();
        ReleaseSkin(instance);
        instance->m_Skin = next;
    }

    bool SetSkin(SpineSceneInstance* instance, const dmhash_t* skin_ids, uint32_t count, dmhash_t* missing)
    {
        SpineSceneData* data = instance->m_SceneData;
        spine::Skin* default_skin = data->m_Skeleton->getDefaultSkin();
        spine::Skin* skin = default_skin;
        spine::Array<spine::Skin*>& skins = data->m_Skeleton->getSkins();
        WornSkin next = {};
        if (count > 1)
            next.m_Composed = new ComposedSkin(skin_ids, count);

        for (uint32_t i = 0; i < count; ++i)
        {
            dmhash_t id = GetSkinId(skin_ids[i]);
            skin = default_skin;
            if (id)
            {
                uint32_t* index = data->m_SkinNameToIndex.Get(id);
                if (!index || *index >= skins.size())
                {
                    if (missing)
                        *missing = skin_ids[i];
                    delete next.m_Composed;
                    return false;
                }
                skin = skins[*index];
            }
            if (!next.m_Composed)
                next.m_SkinId = id;
            else if (skin)
                next.m_Composed->m_Skin.addSkin(*skin);
        }
        WearSkin(instance, next.m_Composed ? &next.m_Composed->m_Skin : skin, next);
        return true;
    }

    void CloneSkin(const SpineSceneInstance* source, SpineSceneInstance* destination)
    {
        WornSkin next = source->m_Skin;
        spine::Skin* skin = source->m_SkeletonInstance->getSkin();
        if (next.m_Composed)
        {
            // The shared source skins may have changed since this combination was made.
            const dmArray<dmhash_t>& ids = next.m_Composed->m_SkinIds;
            next.m_Composed = new ComposedSkin(ids.Begin(), ids.Size());
            next.m_Composed->m_Skin.addSkin(*skin);
            skin = &next.m_Composed->m_Skin;
        }
        WearSkin(destination, skin, next);
    }

    void ReleaseSkin(SpineSceneInstance* instance)
    {
        ComposedSkin* composed = instance->m_Skin.m_Composed;
        if (composed)
        {
            // A shared skin can be cleared while a combination still owns
            // an imported attachment referenced by a timeline or linked mesh.
            spine::Skin::AttachmentMap::Entries entries = composed->m_Skin.getAttachments();
            while (entries.hasNext())
            {
                spine::Attachment* attachment = entries.next()._attachment;
                if (attachment->getSkinRefCount() == 1)
                    RetainOriginal(instance->m_SceneData->m_RetainedAttachments, attachment);
            }
            delete composed;
        }
        instance->m_Skin = WornSkin();
    }

    uint32_t GetSkinIds(const WornSkin* worn, const dmhash_t** skin_ids)
    {
        if (worn->m_Composed)
        {
            *skin_ids = worn->m_Composed->m_SkinIds.Begin();
            return worn->m_Composed->m_SkinIds.Size();
        }
        *skin_ids = &worn->m_SkinId;
        return 1;
    }

    void CaptureSkinIds(const WornSkin& worn, dmArray<dmhash_t>& skin_ids)
    {
        const dmhash_t* ids;
        uint32_t count = GetSkinIds(&worn, &ids);
        skin_ids.SetCapacity(count);
        skin_ids.PushArray(ids, count);
    }
}
