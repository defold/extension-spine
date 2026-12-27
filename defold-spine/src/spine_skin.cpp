#include "spine_skin.h"
#include "res_spine_scene.h"

#include <spine/Skeleton.h>
#include <spine/SkeletonData.h>
#include <spine/Skin.h>

namespace dmSpine
{
    static bool IsDefaultSkin(dmhash_t skin_id)
    {
        static const dmhash_t EMPTY_NAME = dmHashString64("");
        return skin_id == 0 || skin_id == EMPTY_NAME;
    }

    static bool FindSkin(SpineSceneResource* spine_scene, dmhash_t skin_id, spSkin** skin)
    {
        spSkeletonData* skeleton_data = spine_scene->m_Skeleton;
        if (IsDefaultSkin(skin_id))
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

    // Takes ownership of `composed`, which is null if `skin` belongs to the spine scene
    static void WearSkin(spSkeleton* skeleton, WornSkin* worn, spSkin* skin, spSkin* composed, const dmhash_t* skin_ids, uint32_t count)
    {
        // The slots may show attachments of the previous skin until they are reset, so it's released last
        spSkeleton_setSkin(skeleton, skin);
        spSkeleton_setSlotsToSetupPose(skeleton);
        ReleaseSkin(worn);

        worn->m_Composed = composed;
        if (worn->m_SkinIds.Capacity() < count)
            worn->m_SkinIds.SetCapacity(count);
        worn->m_SkinIds.PushArray(skin_ids, count);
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

        spSkin* composed = 0;
        if (count > 1)
        {
            composed = spSkin_create("");
            for (uint32_t i = 0; i < count; ++i)
            {
                FindSkin(spine_scene, skin_ids[i], &skin);
                if (skin)
                    spSkin_addSkin(composed, skin);
            }
            skin = composed;
        }
        else if (count == 1 && IsDefaultSkin(skin_ids[0]))
        {
            count = 0;
        }
        WearSkin(skeleton, worn, skin, composed, skin_ids, count);
        return true;
    }

    void CloneSkin(const spSkeleton* source_skeleton, const WornSkin* source, spSkeleton* skeleton, WornSkin* worn)
    {
        // Copies the skin as it is, since the skins it was composed from may have changed
        spSkin* composed = 0;
        if (source->m_Composed)
        {
            composed = spSkin_create("");
            spSkin_addSkin(composed, source->m_Composed);
        }
        WearSkin(skeleton, worn, composed ? composed : source_skeleton->skin, composed, source->m_SkinIds.Begin(), source->m_SkinIds.Size());
    }

    void ReleaseSkin(WornSkin* worn)
    {
        if (worn->m_Composed)
            spSkin_dispose(worn->m_Composed);
        worn->m_Composed = 0;
        worn->m_SkinIds.SetSize(0);
    }

    uint32_t GetSkinIds(const WornSkin* worn, const dmhash_t** skin_ids)
    {
        static const dmhash_t DEFAULT_SKIN = 0;
        if (worn->m_SkinIds.Empty())
        {
            *skin_ids = &DEFAULT_SKIN;
            return 1;
        }
        *skin_ids = worn->m_SkinIds.Begin();
        return worn->m_SkinIds.Size();
    }
}
