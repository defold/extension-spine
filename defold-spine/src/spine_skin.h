#ifndef DM_SPINE_SKIN_H
#define DM_SPINE_SKIN_H

#include <stdint.h>
#include <dmsdk/dlib/array.h>
#include <dmsdk/dlib/hash.h>

namespace dmSpine
{
    struct SpineSceneInstance;
    struct ComposedSkin;

    // A single skin needs only its id. Combined skins belong to the instance.
    struct WornSkin
    {
        dmhash_t        m_SkinId;       // 0 for the default skin and for composed skins
        ComposedSkin*   m_Composed;     // Only allocated for two or more names
    };

    // Later skins win. No names, 0 and the empty name mean the default skin.
    // On failure the previous skin stays in place and missing receives the unknown id.
    bool SetSkin(SpineSceneInstance* instance, const dmhash_t* skin_ids, uint32_t count, dmhash_t* missing);
    void CloneSkin(const SpineSceneInstance* source, SpineSceneInstance* destination);
    void ReleaseSkin(SpineSceneInstance* instance);

    // GetSkinIds borrows the ids. CaptureSkinIds copies them across a scene reload.
    uint32_t GetSkinIds(const WornSkin* worn, const dmhash_t** skin_ids);
    void CaptureSkinIds(const WornSkin& worn, dmArray<dmhash_t>& skin_ids);
}

#endif // DM_SPINE_SKIN_H
