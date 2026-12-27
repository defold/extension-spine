#ifndef DM_SPINE_SKIN_H
#define DM_SPINE_SKIN_H

#include <stdint.h>
#include <dmsdk/dlib/array.h>
#include <dmsdk/dlib/hash.h>

struct spSkeleton;
struct spSkin;

namespace dmSpine
{
    struct SpineSceneResource;

    // The skin a skeleton instance wears. All zeros is the default skin.
    struct WornSkin
    {
        dmArray<dmhash_t>   m_SkinIds;      // The names the skin was set from. Empty for the default skin
        spSkin*             m_Composed;     // Owned by the instance. 0 unless the skin was set from two or more names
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
