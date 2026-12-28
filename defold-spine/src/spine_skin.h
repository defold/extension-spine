#ifndef DM_SPINE_SKIN_H
#define DM_SPINE_SKIN_H

#include <stdint.h>
#include <dmsdk/dlib/hash.h>

struct spSkeleton;

namespace dmSpine
{
    struct SpineSceneResource;

    // A skin put together from two or more skins, and the names it was set from
    struct ComposedSkin;

    // The skin a skeleton instance wears. All zeros is the default skin.
    // Every instance has one, so what only composed skins need is allocated separately.
    struct WornSkin
    {
        dmhash_t        m_SkinId;       // 0 for the default skin, and for composed skins
        ComposedSkin*   m_Composed;     // Owned by the instance. 0 unless the skin was set from two or more names
    };

    // Sets the skin from a list of names, where later skins win. No names, 0 and the empty name mean the default skin.
    // If a skin is missing, nothing is changed and its name is written to `missing`, unless it's null.
    bool SetSkin(SpineSceneResource* spine_scene, spSkeleton* skeleton, WornSkin* worn, const dmhash_t* skin_ids, uint32_t count, dmhash_t* missing);

    // Puts the skin of one instance on another one. Both must use the same spine scene.
    void CloneSkin(const spSkeleton* source_skeleton, const WornSkin* source, spSkeleton* skeleton, WornSkin* worn);

    // Must be called when the skeleton instance is destroyed. The skeleton may not be used after this.
    void ReleaseSkin(WornSkin* worn);

    // Gets the names the skin was set from. Always at least one, which is 0 for the default skin.
    uint32_t GetSkinIds(const WornSkin* worn, const dmhash_t** skin_ids);
}

#endif // DM_SPINE_SKIN_H
