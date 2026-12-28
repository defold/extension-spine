#include "spine_skin.h"
#include "res_spine_scene.h"

#include <dmsdk/dlib/array.h>

#include <spine/Skeleton.h>
#include <spine/SkeletonData.h>
#include <spine/Skin.h>

namespace dmSpine
{
    struct ComposedSkin
    {
        spSkin*             m_Skin;
        dmArray<dmhash_t>   m_SkinIds;
    };

    static ComposedSkin* CreateComposedSkin(const dmhash_t* skin_ids, uint32_t count)
    {
        ComposedSkin* composed = new ComposedSkin;
        composed->m_Skin = spSkin_create("");
        composed->m_SkinIds.SetCapacity(count);
        composed->m_SkinIds.PushArray(skin_ids, count);
        return composed;
    }

    static dmhash_t GetSkinId(dmhash_t skin_id)
    {
        static const dmhash_t EMPTY_NAME = dmHashString64("");
        return skin_id == EMPTY_NAME ? 0 : skin_id;
    }

    static bool FindSkin(SpineSceneResource* spine_scene, dmhash_t skin_id, spSkin** skin)
    {
        spSkeletonData* skeleton_data = spine_scene->m_Skeleton;
        skin_id = GetSkinId(skin_id);
        if (!skin_id)
        {
            *skin = skeleton_data->defaultSkin; // may be null
            return true;
        }

        uint32_t* index = spine_scene->m_SkinNameToIndex.Get(skin_id);
        if (!index)
            return false;
        *skin = skeleton_data->skins[*index];
        return true;
    }

    static void WearSkin(spSkeleton* skeleton, spSkin* skin, WornSkin* worn, const WornSkin& next)
    {
        // The slots may show attachments of the previous skin until they are reset, so it's released last
        spSkeleton_setSkin(skeleton, skin);
        spSkeleton_setSlotsToSetupPose(skeleton);
        ReleaseSkin(worn);
        *worn = next;
    }

    bool SetSkin(SpineSceneResource* spine_scene, spSkeleton* skeleton, WornSkin* worn, const dmhash_t* skin_ids, uint32_t count, dmhash_t* missing)
    {
        spSkin* skin = spine_scene->m_Skeleton->defaultSkin;
        for (uint32_t i = 0; i < count; ++i)
        {
            if (!FindSkin(spine_scene, skin_ids[i], &skin))
            {
                if (missing)
                    *missing = skin_ids[i];
                return false;
            }
        }

        WornSkin next = {};
        if (count == 1)
        {
            next.m_SkinId = GetSkinId(skin_ids[0]);
        }
        else if (count > 1)
        {
            next.m_Composed = CreateComposedSkin(skin_ids, count);
            for (uint32_t i = 0; i < count; ++i)
            {
                FindSkin(spine_scene, skin_ids[i], &skin);
                if (skin)
                    spSkin_addSkin(next.m_Composed->m_Skin, skin);
            }
            skin = next.m_Composed->m_Skin;
        }
        WearSkin(skeleton, skin, worn, next);
        return true;
    }

    void CloneSkin(const spSkeleton* source_skeleton, const WornSkin* source, spSkeleton* skeleton, WornSkin* worn)
    {
        WornSkin next = *source;
        spSkin* skin = source_skeleton->skin;
        if (source->m_Composed)
        {
            // Copies the skin as it is, since the skins it was composed from may have changed
            const dmArray<dmhash_t>& skin_ids = source->m_Composed->m_SkinIds;
            next.m_Composed = CreateComposedSkin(skin_ids.Begin(), skin_ids.Size());
            spSkin_addSkin(next.m_Composed->m_Skin, source->m_Composed->m_Skin);
            skin = next.m_Composed->m_Skin;
        }
        WearSkin(skeleton, skin, worn, next);
    }

    void ReleaseSkin(WornSkin* worn)
    {
        if (worn->m_Composed)
        {
            spSkin_dispose(worn->m_Composed->m_Skin);
            delete worn->m_Composed;
        }
        *worn = WornSkin();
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
}
