#include "gui_node_spine.h"
#include "res_spine_scene.h"
#include "spine_skin_utils.h"
#include "spine_ik.h"
#include "spine_track_bindings.h"
#include <common/vertices.h>

#include <dmsdk/dlib/buffer.h>
#include <dmsdk/dlib/dstrings.h>
#include <dmsdk/dlib/log.h>
#include <dmsdk/dlib/math.h>
#include <dmsdk/dlib/profile.h>
#include <dmsdk/gameobject/gameobject.h>
#include <dmsdk/gamesys/gui.h>
#include <dmsdk/script/script.h>

#include <spine/Extension.h>
#include <spine/Skeleton.h>
#include <spine/SkeletonRenderer.h>
#include <spine/Slot.h>
#include <spine/SlotData.h>
#include <spine/AnimationState.h>
#include <spine/Animation.h>
#include <spine/Attachment.h>
#include <spine/RegionAttachment.h>
#include <spine/MeshAttachment.h>
#include <spine/Bone.h>
#include <spine/BoneData.h>
#include <spine/IkConstraint.h>
#include <spine/Skin.h>
#include <spine/Event.h>
#include <spine/EventData.h>
#include <spine/Constraint.h>

#include "spine_ddf.h" // generated from the spine_ddf.proto
#include "script_spine_gui.h"
#include "gui_spine.h"
#include "spine_gui_common.h"

DM_PROPERTY_EXTERN(rmtp_Spine);
DM_PROPERTY_EXTERN(rmtp_SpineBones);
DM_PROPERTY_U32(rmtp_SpineGuiNodes, 0, PROFILE_PROPERTY_FRAME_RESET, "", &rmtp_Spine);

namespace dmSpine
{
static const dmhash_t SPINE_DEFAULT_ANIMATION   = dmHashString64("spine_default_animation");
static const dmhash_t SPINE_SKIN                = dmHashString64("spine_skin");
static const dmhash_t SPINE_CREATE_BONES        = dmHashString64("spine_create_bones");

struct GuiNodeTypeContext
{
    spine::SkeletonRenderer* m_SkeletonRenderer;
};

struct BoneBinding
{
    dmGui::HNode m_Node;
    dmhash_t     m_QualifiedName;
    dmhash_t     m_Name;
    spine::Bone* m_Bone;
};

struct InternalGuiNode : SpineSceneInstance
{
    dmhash_t            m_SpinePath;
    SpineSceneResource* m_SpineScene;
    dmArray<dmSpine::GuiSpineAnimationTrack> m_AnimationTracks;
    TrackCallbacks      m_Callbacks;
    
    dmVMath::Matrix4    m_Transform; // the world transform

    dmGui::HScene       m_GuiScene;
    dmGui::HNode        m_GuiNode;
    dmGui::AdjustMode   m_AdjustMode;
    const char*         m_Id;

    dmArray<BoneBinding> m_Bones;

    // GUI positions and node targets both persist until replaced or reset.
    dmArray<GuiIKTarget> m_IKTargets;

    uint8_t             m_FindBones : 1;
    uint8_t             m_FirstUpdate : 1;
    uint8_t             m_IsClone : 1;
    uint8_t             : 5;

    InternalGuiNode()
    : m_SpinePath(0)
    , m_SpineScene(0)
    , m_Id(0)
    , m_FindBones(0)
    , m_FirstUpdate(1)
    , m_IsClone(0)
    {}
};

static bool SetupNode(dmhash_t path, SpineSceneResource* resource, InternalGuiNode* node, bool create_bones, bool reload = false);
static void DestroySpineState(InternalGuiNode* node);
static void ApplyIKTargets(InternalGuiNode* node);

static bool GetCustomHashProperty(dmGui::HScene scene, dmGui::HNode node, dmhash_t property_id, dmhash_t* value)
{
    dmGui::CustomProperty property;
    dmGui::Result result = dmGui::GetNodeCustomProperty(scene, node, property_id, &property);
    if (result == dmGui::RESULT_RESOURCE_NOT_FOUND)
    {
        *value = 0;
        return true;
    }
    if (result != dmGui::RESULT_OK)
    {
        dmLogError("Failed to get GUI custom property '%s'", dmHashReverseSafe64(property_id));
        return false;
    }

    switch (property.m_Type)
    {
    case dmGui::CUSTOM_PROPERTY_TYPE_HASH:
        *value = property.m_Hash;
        return true;
    case dmGui::CUSTOM_PROPERTY_TYPE_STRING:
        *value = dmHashString64(property.m_String ? property.m_String : "");
        return true;
    default:
        dmLogError("GUI custom property '%s' has unsupported type %d", dmHashReverseSafe64(property_id), property.m_Type);
        return false;
    }
}

static bool GetCustomBoolProperty(dmGui::HScene scene, dmGui::HNode node, dmhash_t property_id, bool* value)
{
    dmGui::CustomProperty property;
    dmGui::Result result = dmGui::GetNodeCustomProperty(scene, node, property_id, &property);
    if (result == dmGui::RESULT_RESOURCE_NOT_FOUND)
    {
        *value = false;
        return true;
    }
    if (result != dmGui::RESULT_OK)
    {
        dmLogError("Failed to get GUI custom property '%s'", dmHashReverseSafe64(property_id));
        return false;
    }
    if (property.m_Type != dmGui::CUSTOM_PROPERTY_TYPE_BOOLEAN)
    {
        dmLogError("GUI custom property '%s' has unsupported type %d", dmHashReverseSafe64(property_id), property.m_Type);
        return false;
    }

    *value = property.m_Boolean;
    return true;
}

static inline bool IsLooping(dmGui::Playback playback)
{
    return  playback == dmGui::PLAYBACK_LOOP_BACKWARD ||
            playback == dmGui::PLAYBACK_LOOP_FORWARD ||
            playback == dmGui::PLAYBACK_LOOP_PINGPONG;
}

static inline bool IsReverse(dmGui::Playback playback)
{
    return  playback == dmGui::PLAYBACK_LOOP_BACKWARD ||
            playback == dmGui::PLAYBACK_ONCE_BACKWARD;
}

static inline bool IsPingPong(dmGui::Playback playback)
{
    return  playback == dmGui::PLAYBACK_LOOP_PINGPONG ||
            playback == dmGui::PLAYBACK_ONCE_PINGPONG;
}

// static void printStack(lua_State* L)
// {
//     int top = lua_gettop(L);
//     int bottom = 1;
//     lua_getglobal(L, "tostring");
//     for(int i = top; i >= bottom; i--)
//     {
//         lua_pushvalue(L, -1);
//         lua_pushvalue(L, i);
//         lua_pcall(L, 1, 1, 0);
//         const char *str = lua_tostring(L, -1);
//         if (str) {
//             printf("%2d: %s\n", i, str);
//         }else{
//             printf("%2d: %s\n", i, luaL_typename(L, i));
//         }
//         lua_pop(L, 1);
//     }
//     lua_pop(L, 1);
// }


static GuiSpineAnimationTrack* GetTrackFromIndex(InternalGuiNode* node, int track_index)
{
    if (track_index < 0 || track_index >= node->m_AnimationTracks.Size())
        return nullptr;
    return &node->m_AnimationTracks[track_index];
}

static void SendAnimationDone(InternalGuiNode* node, spine::AnimationState* state, spine::TrackEntry* entry, spine::Event* event)
{
    GuiSpineAnimationTrack* track = GetTrackFromIndex(node, entry->getTrackIndex());
    if (!track)
        return;

    dmGameSystemDDF::SpineAnimationDone message;
    message.m_AnimationId = dmHashString64(entry->getAnimation().getName().buffer());
    message.m_Playback    = track->m_Playback;
    message.m_Track       = entry->getTrackIndex() + 1; // Convert to 1-based indexing for API

    // Send to track-specific callback if available
    if (track->m_CallbackInfo && dmScript::IsCallbackValid(track->m_CallbackInfo))
    {
        // Consume the callback before Lua can reload or replace this track.
        dmScript::LuaCallbackInfo* cbk = track->m_CallbackInfo;
        track->m_CallbackInfo = 0;

        lua_State* L = dmScript::GetCallbackLuaContext(cbk);
        DM_LUA_STACK_CHECK(L, 0);

        node->m_Callbacks.Begin();
        if (dmScript::SetupCallback(cbk))
        {
            dmGui::LuaPushNode(L, node->m_GuiScene, node->m_GuiNode);
            dmScript::PushHash(L, dmGameSystemDDF::SpineAnimationDone::m_DDFDescriptor->m_NameHash);
            dmScript::PushDDF(L, dmGameSystemDDF::SpineAnimationDone::m_DDFDescriptor, (const char*)&message, true);

            dmScript::PCall(L, 4, 0); // instance + 3
            dmScript::TeardownCallback(cbk);
        }
        node->m_Callbacks.End();
        node->m_Callbacks.Release(cbk);
    }
}

static void SendSpineEvent(InternalGuiNode* node, spine::AnimationState* state, spine::TrackEntry* entry, spine::Event* event)
{
    GuiSpineAnimationTrack* track = GetTrackFromIndex(node, entry->getTrackIndex());
    if (!track)
        return;

    dmGameSystemDDF::SpineEvent message;
    message.m_AnimationId = dmHashString64(entry->getAnimation().getName().buffer());
    message.m_EventId     = dmHashString64(event->getData().getName().buffer());
    message.m_BlendWeight = 0.0f;//keyframe_event->m_BlendWeight;
    message.m_T           = event->getTime();
    message.m_Integer     = event->getInt();
    message.m_Float       = event->getFloat();
    const char* event_string = event->getString().buffer();
    message.m_String      = dmHashString64(event_string ? event_string : "");
    message.m_Node.m_Ref  = 0;
    message.m_Node.m_ContextTableRef = 0;
    message.m_Track       = entry->getTrackIndex() + 1; // Convert to 1-based indexing for API

    // Send to track-specific callback if available
    if (track->m_CallbackInfo && dmScript::IsCallbackValid(track->m_CallbackInfo))
    {
        // Take a local copy of the callback pointer in case it's cleared/replaced
        // during the callback execution by gui.play_spine_anim().
        // Fix https://github.com/defold/extension-spine/issues/240
        dmScript::LuaCallbackInfo* cbk = track->m_CallbackInfo;
        lua_State* L = dmScript::GetCallbackLuaContext(cbk);
        DM_LUA_STACK_CHECK(L, 0);

        node->m_Callbacks.Begin();
        if (dmScript::SetupCallback(cbk))
        {
            dmGui::LuaPushNode(L, node->m_GuiScene, node->m_GuiNode);
            dmScript::PushHash(L, dmGameSystemDDF::SpineEvent::m_DDFDescriptor->m_NameHash);
            dmScript::PushDDF(L, dmGameSystemDDF::SpineEvent::m_DDFDescriptor, (const char*)&message, true);

            dmScript::PCall(L, 4, 0); // instance + 3
            dmScript::TeardownCallback(cbk);
        }
        node->m_Callbacks.End();
        
        // Note: For spine events, we don't clear the callback since events can occur multiple times
        // during an animation. The callback will be cleared when the animation completes or is cancelled.
    }
}

static void SpineEventListener(spine::AnimationState* state, spine::EventType type, spine::TrackEntry* entry, spine::Event* event, void* user_data)
{
    InternalGuiNode* node = (InternalGuiNode*)user_data;
    // A prior event in this queue may have started a replacement animation.
    GuiSpineAnimationTrack* track = GetTrackFromIndex(node, entry->getTrackIndex());
    if (!AcceptTrackEvent(track, entry, type))
        return;

    switch (type)
    {
    case spine::EventType_Complete:
        if (!IsLooping(track->m_Playback))
            SendAnimationDone(node, state, entry, event);

        track = GetTrackFromIndex(node, entry->getTrackIndex());
        if (AcceptTrackEvent(track, entry, type) && IsPingPong(track->m_Playback))
            track->m_AnimationInstance->setReverse(!track->m_AnimationInstance->getReverse());
        break;
    case spine::EventType_Dispose:
        node->m_Callbacks.Release(track->m_CallbackInfo);
        track->m_AnimationInstance = nullptr;
        track->m_AnimationId = 0;
        break;
    case spine::EventType_Event:
        SendSpineEvent(node, state, entry, event);
        break;
    default:
        break;
    }
}

static const uint32_t INVALID_ANIMATION_INDEX = 0xFFFFFFFF;

static inline uint32_t FindAnimationIndex(InternalGuiNode* node, dmhash_t animation)
{
    SpineSceneData* scene_data = node->m_SceneData;
    uint32_t* index = scene_data->m_AnimationNameToIndex.Get(animation);
    return index ? *index : INVALID_ANIMATION_INDEX;
}

static bool PlayAnimation(InternalGuiNode* node, dmhash_t animation_id, dmGui::Playback playback,
                            float blend_duration, float offset, float playback_rate, int32_t track, dmScript::LuaCallbackInfo* callback)
{
    SpineSceneData* scene_data = node->m_SceneData;
    uint32_t index = FindAnimationIndex(node, animation_id);
    if (index == INVALID_ANIMATION_INDEX)
    {
        dmLogError("No animation '%s' found", dmHashReverseSafe64(animation_id));
        return false;
    }
    spine::Array<spine::Animation*>& animations = scene_data->m_Skeleton->getAnimations();
    if (index >= animations.size())
    {
        dmLogError("Animation index %u is too large. Number of animations are %u", index, (uint32_t)animations.size());
        return false;
    }

    int trackIndex = track - 1; // Convert from 1-based to 0-based indexing
    int loop = IsLooping(playback);

    spine::Animation* animation = animations[index];

    // Ensure we have enough tracks
    if (trackIndex >= node->m_AnimationTracks.Capacity())
    {
        node->m_AnimationTracks.SetCapacity(trackIndex + 4);
    }

    while (trackIndex >= node->m_AnimationTracks.Size())
    {
        GuiSpineAnimationTrack track = {};
        track.m_Playback = dmGui::PLAYBACK_LOOP_FORWARD;
        node->m_AnimationTracks.Push(track);
    }

    GuiSpineAnimationTrack& targetTrack = node->m_AnimationTracks[trackIndex];

    // Clear any existing callback for this track
    node->m_Callbacks.Release(targetTrack.m_CallbackInfo);

    // Replaying the same animation before its first update can synchronously
    // dispose the old entry and clear its ID inside setAnimation().
    targetTrack.m_AnimationInstance = &node->m_AnimationStateInstance->setAnimation(trackIndex, *animation, loop != 0);
    targetTrack.m_QueuedEntry = 0;
    targetTrack.m_AnimationId = animation_id;
    targetTrack.m_Playback = playback;
    targetTrack.m_CallbackInfo = callback;

    // Configure animation properties
    targetTrack.m_AnimationInstance->setTimeScale(playback_rate);
    targetTrack.m_AnimationInstance->setReverse(IsReverse(playback));
    targetTrack.m_AnimationInstance->setMixDuration(blend_duration);
    targetTrack.m_AnimationInstance->setTrackTime(dmMath::Clamp(offset,
        targetTrack.m_AnimationInstance->getAnimationStart(),
        targetTrack.m_AnimationInstance->getAnimationEnd()));


    return true;
}

// SCRIPTING

static void FindClonedBones(InternalGuiNode* node);

bool SetScene(dmGui::HScene scene, dmGui::HNode hnode, dmhash_t spine_scene)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);

    SpineSceneResource* resource = (SpineSceneResource*)dmSpine::GetResource(scene, spine_scene, dmSpine::SPINE_SCENE_SUFFIX);
    if (!resource)
        return false;

    // The wrapper remains stable across a resource recreate, but its generation changes.
    if (spine_scene == node->m_SpinePath && resource == node->m_SpineScene)
        return ReloadSceneResource(scene, hnode, resource);

    return SetupNode(spine_scene, resource, node, true);
}

dmhash_t GetScene(dmGui::HScene scene, dmGui::HNode hnode)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    return node->m_SpinePath;
}

dmGui::HNode GetBone(dmGui::HScene scene, dmGui::HNode hnode, dmhash_t bone_id)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    FindClonedBones(node);
    for (uint32_t i = 0; i < node->m_Bones.Size(); ++i)
    {
        if (node->m_Bones[i].m_QualifiedName == bone_id)
            return node->m_Bones[i].m_Node;
    }
    for (uint32_t i = 0; i < node->m_Bones.Size(); ++i)
    {
        if (node->m_Bones[i].m_Name == bone_id)
            return node->m_Bones[i].m_Node;
    }
    return 0;
}

bool PlayAnimation(dmGui::HScene scene, dmGui::HNode hnode, dmhash_t animation_id, dmGui::Playback playback,
                            float blend_duration, float offset, float playback_rate, int32_t track, dmScript::LuaCallbackInfo* callback)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    return PlayAnimation(node, animation_id, playback, blend_duration, offset, playback_rate, track, callback);
}

static void CancelTrackAnimation(InternalGuiNode* node, int32_t track_index)
{
    GuiSpineAnimationTrack* track = GetTrackFromIndex(node, track_index);
    if (!track || !track->m_AnimationInstance)
        return;

    node->m_AnimationStateInstance->clearTrack(track->m_AnimationInstance->getTrackIndex());

    node->m_Callbacks.Release(track->m_CallbackInfo);
    track->m_AnimationInstance = nullptr;
    track->m_AnimationId = 0;
}

static void CancelAllAnimations(InternalGuiNode* node)
{
    for (int32_t i = 0; i < node->m_AnimationTracks.Size(); i++) {
        CancelTrackAnimation(node, i);
    }
}

void CancelAnimation(dmGui::HScene scene, dmGui::HNode hnode)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    CancelAllAnimations(node);
}

void CancelAnimation(dmGui::HScene scene, dmGui::HNode hnode, int32_t track)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);

    int trackIndex = track - 1; // Convert from 1-based to 0-based indexing
    CancelTrackAnimation(node, trackIndex);
}

bool AddSkin(dmGui::HScene scene, dmGui::HNode hnode, dmhash_t skin_id_a, dmhash_t skin_id_b){
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    spine::Skin* skin_a = node->m_SceneData->m_Skeleton->getDefaultSkin();
    spine::Skin* skin_b = node->m_SceneData->m_Skeleton->getDefaultSkin();
    spine::Array<spine::Skin*>& skins = node->m_SceneData->m_Skeleton->getSkins();

    if (skin_id_a)
    {
        uint32_t* index = node->m_SceneData->m_SkinNameToIndex.Get(skin_id_a);
        if (!index)
        {
            dmLogError("No skin '%s' found", dmHashReverseSafe64(skin_id_a));
            return false;
        }

        skin_a = skins[*index];
    }

    if (skin_id_b)
    {
        uint32_t* index = node->m_SceneData->m_SkinNameToIndex.Get(skin_id_b);
        if (!index)
        {
            dmLogError("No skin '%s' found", dmHashReverseSafe64(skin_id_b));
            return false;
        }

        skin_b = skins[*index];
    }

    if (!skin_a || !skin_b)
        return false;

    MergeSkin(node->m_SceneData->m_RetainedAttachments, node->m_SkeletonInstance, skin_a, skin_b, SKIN_ADD);
    return true;
}

bool CopySkin(dmGui::HScene scene, dmGui::HNode hnode, dmhash_t skin_id_a, dmhash_t skin_id_b){
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    spine::Skin* skin_a = node->m_SceneData->m_Skeleton->getDefaultSkin();
    spine::Skin* skin_b = node->m_SceneData->m_Skeleton->getDefaultSkin();
    spine::Array<spine::Skin*>& skins = node->m_SceneData->m_Skeleton->getSkins();

    if (skin_id_a)
    {
        uint32_t* index = node->m_SceneData->m_SkinNameToIndex.Get(skin_id_a);
        if (!index)
        {
            return false;
        }

        skin_a = skins[*index];
    }
    if (skin_id_b)
    {
        uint32_t* index = node->m_SceneData->m_SkinNameToIndex.Get(skin_id_b);
        if (!index)
        {
            return false;
        }

        skin_b = skins[*index];
    }

    if (!skin_a || !skin_b)
        return false;

    MergeSkin(node->m_SceneData->m_RetainedAttachments, node->m_SkeletonInstance, skin_a, skin_b, SKIN_COPY);
    return true;
}

bool ClearSkin(dmGui::HScene scene, dmGui::HNode hnode, dmhash_t skin_id){
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    spine::Skin* skin = node->m_SceneData->m_Skeleton->getDefaultSkin();
    spine::Array<spine::Skin*>& skins = node->m_SceneData->m_Skeleton->getSkins();

    if (skin_id)
    {
        uint32_t* index = node->m_SceneData->m_SkinNameToIndex.Get(skin_id);
        if (!index)
        {
            return false;
        }

        skin = skins[*index];
    }

    if (!skin)
        return false;

    ClearSkinAttachments(node->m_SceneData->m_RetainedAttachments, node->m_SkeletonInstance, skin);
    return true;
}

bool SetSkin(dmGui::HScene scene, dmGui::HNode hnode, const dmhash_t* skin_ids, uint32_t count, dmhash_t* missing)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    return SetSkin(node, skin_ids, count, missing);
}

uint32_t GetSkin(dmGui::HScene scene, dmGui::HNode hnode, const dmhash_t** skin_ids)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    return GetSkinIds(&node->m_Skin, skin_ids);
}

dmhash_t GetAnimation(dmGui::HScene scene, dmGui::HNode hnode, int32_t track)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);

    int trackIndex = track - 1;
    GuiSpineAnimationTrack* targetTrack = GetTrackFromIndex(node, trackIndex);
    return targetTrack ? targetTrack->m_AnimationId : 0;
}

bool SetCursor(dmGui::HScene scene, dmGui::HNode hnode, float cursor, int32_t track)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);

    int trackIndex = track - 1;
    GuiSpineAnimationTrack* targetTrack = GetTrackFromIndex(node, trackIndex);
    if (!targetTrack || !targetTrack->m_AnimationInstance)
    {
        return false;
    }

    float unit_0_1 = fmodf(cursor + 1.0f, 1.0f);

    float duration = targetTrack->m_AnimationInstance->getAnimationEnd() - targetTrack->m_AnimationInstance->getAnimationStart();
    float t = unit_0_1 * duration;

    SeekTrack(*targetTrack->m_AnimationInstance, t);
    return true;
}

float GetCursor(dmGui::HScene scene, dmGui::HNode hnode, int32_t track)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);

    int trackIndex = track - 1;
    GuiSpineAnimationTrack* targetTrack = GetTrackFromIndex(node, trackIndex);
    if (!targetTrack || !targetTrack->m_AnimationInstance)
    {
        return 0.0f;
    }

    spine::TrackEntry* entry = targetTrack->m_AnimationInstance;
    float unit = 0.0f;
    if (entry)
    {
        float duration = entry->getAnimationEnd() - entry->getAnimationStart();
        if (duration != 0)
        {
            unit = fmodf(entry->getTrackTime(), duration) / duration;
        }
    }
    return unit;
}

bool SetPlaybackRate(dmGui::HScene scene, dmGui::HNode hnode, float playback_rate, int32_t track)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);

    int trackIndex = track - 1;
    GuiSpineAnimationTrack* targetTrack = GetTrackFromIndex(node, trackIndex);
    if (!targetTrack || !targetTrack->m_AnimationInstance)
        return false;

    targetTrack->m_AnimationInstance->setTimeScale(playback_rate);
    return true;
}

float GetPlaybackRate(dmGui::HScene scene, dmGui::HNode hnode, int32_t track)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);

    int trackIndex = track - 1;
    GuiSpineAnimationTrack* targetTrack = GetTrackFromIndex(node, trackIndex);
    if (!targetTrack || !targetTrack->m_AnimationInstance)
        return 1.0f;

    return targetTrack->m_AnimationInstance->getTimeScale();
}

bool SetAttachment(dmGui::HScene scene, dmGui::HNode hnode, dmhash_t slot_id, dmhash_t attachment_id)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    SpineSceneData* scene_data = node->m_SceneData;

    uint32_t* index = scene_data->m_SlotNameToIndex.Get(slot_id);
    if (!index)
    {
        dmLogError("No slot named '%s'", dmHashReverseSafe64(slot_id));
        return false;
    }

    const char* attachment_name = 0;
    if (attachment_id)
    {
        const char** p_attachment_name = scene_data->m_AttachmentHashToName.Get(attachment_id);
        if (!p_attachment_name)
        {
            dmLogError("No attachment named '%s'", dmHashReverseSafe64(attachment_id));
            return false;
        }
        attachment_name = *p_attachment_name;
    }

    spine::Array<spine::Slot*>& slots = node->m_SkeletonInstance->getSlots();
    if (*index >= slots.size())
        return false;

    spine::Slot* slot = slots[*index];
    spine::Attachment* attachment = 0;
    if (attachment_name)
    {
        attachment = node->m_SkeletonInstance->getAttachment((int)*index, attachment_name);
        if (!attachment)
            return false;
    }
    slot->getPose().setAttachment(attachment);
    return true;
}

bool SetSlotColor(dmGui::HScene scene, dmGui::HNode hnode, dmhash_t slot_id, Vectormath::Aos::Vector4* color)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    SpineSceneData* scene_data = node->m_SceneData;

    uint32_t* index = scene_data->m_SlotNameToIndex.Get(slot_id);
    if (!index)
    {
        dmLogError("No slot named '%s'", dmHashReverseSafe64(slot_id));
        return false;
    }

    spine::Array<spine::Slot*>& slots = node->m_SkeletonInstance->getSlots();
    if (*index >= slots.size())
        return false;

    spine::Slot* slot = slots[*index];
    slot->getPose().getColor().set(color->getX(), color->getY(), color->getZ(), color->getW());

    return true;
}

void PhysicsTranslate(dmGui::HScene scene, dmGui::HNode hnode, Vectormath::Aos::Vector3* translation)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    node->m_SkeletonInstance->physicsTranslate(translation->getX(), translation->getY());
}

void PhysicsRotate(dmGui::HScene scene, dmGui::HNode hnode, Vectormath::Aos::Vector3* center, float degrees)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    node->m_SkeletonInstance->physicsRotate(center->getX(), center->getY(), degrees);
}


// END SCRIPTING

static void UpdateTransform(dmGui::HScene scene, dmGui::HNode node, spine::Bone* bone)
{
    spine::BonePose& pose = bone->getAppliedPose();
    float rotation = pose.getWorldRotationX();
    float sx = pose.getWorldScaleX();
    float sy = pose.getWorldScaleY();

    dmGui::SetNodeProperty(scene, node, dmGui::PROPERTY_POSITION, dmVMath::Vector4(pose.getWorldX(), pose.getWorldY(), 0, 0));
    dmGui::SetNodeProperty(scene, node, dmGui::PROPERTY_EULER, dmVMath::Vector4(0, 0, rotation, 0));
    dmGui::SetNodeProperty(scene, node, dmGui::PROPERTY_SCALE, dmVMath::Vector4(sx, sy, 1, 0));
}

static bool AddBone(InternalGuiNode* node, spine::Bone* bone)
{
    dmGui::HScene scene = node->m_GuiScene;
    spine::BonePose& pose = bone->getPose();
    dmVMath::Point3 position = dmVMath::Point3(pose.getX(), pose.getY(), 0);
    dmGui::HNode gui_bone = dmGui::NewNode(scene, position, dmVMath::Vector3(0,0,0), dmGui::NODE_TYPE_BOX, 0);
    if (!gui_bone)
        return false;

    // A clone keeps the original qualified Spine name for get_spine_bone.
    // Bones added after clone_tree need their own scene-wide GUI IDs.
    char id_str[256];
    dmSnPrintf(id_str, sizeof(id_str), "%s/%s", node->m_Id, bone->getData().getName().buffer());
    dmhash_t bone_id = dmHashString64(id_str);
    dmhash_t gui_id = bone_id;
    if (node->m_IsClone)
    {
        dmSnPrintf(id_str, sizeof(id_str), "__spine_bone_%u", (unsigned)gui_bone);
        gui_id = dmHashString64(id_str);
    }

    dmGui::SetNodeId(scene, gui_bone, gui_id);
    dmGui::SetNodeAdjustMode(scene, gui_bone, node->m_AdjustMode);
    dmGui::SetNodeParent(scene, gui_bone, node->m_GuiNode, false);
    dmGui::SetNodeIsBone(scene, gui_bone, true);

    UpdateTransform(scene, gui_bone, bone);

    BoneBinding binding = {gui_bone, bone_id, dmHashString64(bone->getData().getName().buffer()), bone};
    node->m_Bones.Push(binding);
    return true;
}

static bool CreateBones(InternalGuiNode* node, spine::Bone* bone)
{
    if (!AddBone(node, bone))
        return false;
    spine::Array<spine::Bone*>& children = bone->getChildren();
    for (size_t i = 0; i < children.size(); ++i)
    {
        spine::Bone* child_bone = children[i];

        if (!CreateBones(node, child_bone))
            return false;
    }
    return true;
}

static void DetachBoneTargets(dmGui::HScene scene, const BoneBinding* bones, uint32_t count)
{
    if (!count)
        return;

    // Targets can follow a bone on another Spine node in this GUI scene.
    const dmArray<dmGui::HNode>* nodes = GuiSpineGetNodes(scene);
    for (uint32_t i = 0; nodes && i < nodes->Size(); ++i)
    {
        InternalGuiNode* owner = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, (*nodes)[i]);
        if (!owner)
            continue;
        for (uint32_t j = owner->m_IKTargets.Size(); j > 0; --j)
        {
            dmGui::HNode target = owner->m_IKTargets[j - 1].m_TargetNode;
            if (target == dmGui::INVALID_HANDLE)
                continue;
            for (uint32_t k = 0; k < count; ++k)
            {
                if (target == bones[k].m_Node)
                {
                    owner->m_IKTargets.EraseSwap(j - 1);
                    break;
                }
            }
        }
    }
}

static void RemoveBones(InternalGuiNode* node, const BoneBinding* bones, uint32_t count)
{
    dmGui::HScene scene = node->m_GuiScene;
    DetachBoneTargets(scene, bones, count);
    for (uint32_t i = 0; i < count; ++i)
    {
        // Deleting a GUI node recursively deletes its children. Keep user-owned
        // nodes alive on the Spine parent when their attachment bone is gone.
        dmGui::HNode bone = bones[i].m_Node;
        dmGui::HNode child = dmGui::GetFirstChildNode(scene, bone);
        while (child != dmGui::INVALID_HANDLE)
        {
            dmGui::HNode next = dmGui::GetNextNode(scene, child);
            dmGui::SetNodeParent(scene, child, node->m_GuiNode, true);
            child = next;
        }
        dmGui::DeleteNode(scene, bone);
    }
}

static bool RebindBones(InternalGuiNode* node)
{
    spine::Array<spine::Bone*>& bones = node->m_SkeletonInstance->getBones();
    dmHashTable64<spine::Bone*> remaining;
    uint32_t count = (uint32_t)bones.size();
    remaining.SetCapacity(count, count);
    for (uint32_t i = 0; i < count; ++i)
        remaining.Put(dmHashString64(bones[i]->getData().getName().buffer()), bones[i]);

    // Keep GUI sibling order for clone_tree even if the new skeleton changed
    // bone order. Release missing nodes before allocating any new ones.
    uint32_t kept = 0;
    for (uint32_t i = 0; i < node->m_Bones.Size(); ++i)
    {
        BoneBinding binding = node->m_Bones[i];
        spine::Bone** bone = remaining.Get(binding.m_Name);
        if (!bone)
        {
            RemoveBones(node, &binding, 1);
            continue;
        }
        binding.m_Bone = *bone;
        node->m_Bones[kept++] = binding;
        UpdateTransform(node->m_GuiScene, binding.m_Node, binding.m_Bone);
        remaining.Erase(binding.m_Name);
    }
    node->m_Bones.SetSize(kept);
    for (uint32_t i = 0; i < count && !remaining.Empty(); ++i)
    {
        if (remaining.Get(dmHashString64(bones[i]->getData().getName().buffer())) && !AddBone(node, bones[i]))
            return false;
    }
    return true;
}

static bool CreateBones(InternalGuiNode* node)
{
    if (node->m_Id == 0)
    {
        // If we don't have an id, we have no way of getting the bones by name anyways
        // since the names are a combination of the "node_id/bone_name"
        // If we wanted to in the future, we can add an id parameter to gui.new_spine_node()
        return true;
    }

    uint32_t num_bones = (uint32_t)node->m_SkeletonInstance->getBones().size();
    if (node->m_Bones.Capacity() < num_bones)
        node->m_Bones.SetCapacity(num_bones);

    if (!node->m_Bones.Empty())
        return RebindBones(node);
    return CreateBones(node, node->m_SkeletonInstance->getRootBone());
}

static void UpdateBones(InternalGuiNode* node)
{
    dmGui::HScene scene = node->m_GuiScene;
    uint32_t num_bones = node->m_Bones.Size();

    DM_PROPERTY_ADD_U32(rmtp_SpineBones, num_bones);
    for (uint32_t i = 0; i < num_bones; ++i)
    {
        const BoneBinding& binding = node->m_Bones[i];
        UpdateTransform(scene, binding.m_Node, binding.m_Bone);
    }
}

static void FindClonedBones(InternalGuiNode* node)
{
    if (!node->m_FindBones)
        return;
    node->m_FindBones = 0;

    // AddBone puts every bone directly under the Spine node. clone_tree
    // preserves their sibling order, while a shallow clone has no children.
    uint32_t found = 0;
    dmGui::HNode child = dmGui::GetFirstChildNode(node->m_GuiScene, node->m_GuiNode);
    while (child != dmGui::INVALID_HANDLE && found < node->m_Bones.Size())
    {
        if (dmGui::GetNodeIsBone(node->m_GuiScene, child))
            node->m_Bones[found++].m_Node = child;
        child = dmGui::GetNextNode(node->m_GuiScene, child);
    }
    node->m_Bones.SetSize(found);
}

static void DestroySpineState(InternalGuiNode* node)
{
    // Clean up all track callbacks
    for (int32_t i = 0; i < node->m_AnimationTracks.Size(); i++)
    {
        node->m_Callbacks.Release(node->m_AnimationTracks[i].m_CallbackInfo);
    }
    node->m_AnimationTracks.SetSize(0);

    node->ReleaseInstance();
    node->m_SpineScene = 0;
}

static void* GuiCreate(const dmGameSystem::CompGuiNodeContext* ctx, void* context, dmGui::HScene scene, dmGui::HNode node, uint32_t custom_type)
{
    InternalGuiNode* node_data = new InternalGuiNode();
    node_data->m_GuiScene = scene;
    node_data->m_GuiNode = node;
    node_data->m_FirstUpdate = 1;
    dmSpine::GuiSpineSceneRetain(scene);
    dmSpine::GuiSpineRegisterNode(scene, node);
    return node_data;
}

static void GuiDestroy(const dmGameSystem::CompGuiNodeContext* ctx, const dmGameSystem::CustomNodeCtx* nodectx)
{
    InternalGuiNode* node = (InternalGuiNode*)nodectx->m_NodeData;
    // The GUI system owns the child nodes during final destruction.
    FindClonedBones(node);
    DetachBoneTargets(node->m_GuiScene, node->m_Bones.Begin(), node->m_Bones.Size());
    DestroySpineState(node);
    delete node;
    dmSpine::GuiSpineSceneRelease(nodectx->m_Scene);
    dmSpine::GuiSpineUnregisterNode(nodectx->m_Scene, nodectx->m_Node);
}

static bool SetupNode(dmhash_t path, SpineSceneResource* resource, InternalGuiNode* node, bool create_bones, bool reload)
{
    SpineSceneData* scene_data = RetainSceneData(resource);
    if (!scene_data)
    {
        dmLogError("%s: Spine scene has no data", __FUNCTION__);
        return false;
    }

    // Scene swaps, cloned nodes, reloads and layout changes all reuse this node.
    // Discover cloned children before replacing the old skeleton.
    FindClonedBones(node);
    if (!reload)
    {
        RemoveBones(node, node->m_Bones.Begin(), node->m_Bones.Size());
        node->m_Bones.SetSize(0);
        node->m_IKTargets.SetSize(0);
    }
    DestroySpineState(node);

    node->m_SpinePath    = path;
    node->m_SpineScene   = resource;
    node->m_SceneData    = scene_data;

    node->m_SkeletonInstance = new spine::Skeleton(*node->m_SceneData->m_Skeleton);
    if (!node->m_SkeletonInstance)
    {
        dmLogError("%s: Failed to create skeleton instance", __FUNCTION__);
        DestroySpineState(node);
        return false;
    }

    SetSkin(node, 0, 0, 0);

    node->m_AnimationStateInstance = new spine::AnimationState(*node->m_SceneData->m_AnimationStateData);
    if (!node->m_AnimationStateInstance)
    {
        dmLogError("%s: Failed to create animation state instance", __FUNCTION__);
        DestroySpineState(node);
        return false;
    }

    // Reload restores the visible pose before enabling notifications.
    if (!reload)
        node->m_AnimationStateInstance->setListener(SpineEventListener, node);

    // Initialize animation tracks array
    if (node->m_AnimationTracks.Capacity() < 8)
        node->m_AnimationTracks.SetCapacity(8);

    node->m_SkeletonInstance->setupPose();
    node->m_SkeletonInstance->updateWorldTransform(spine::Physics_None);

    node->m_Transform = dmVMath::Matrix4::identity();

    dmGui::SetNodeTexture(node->m_GuiScene, node->m_GuiNode, dmGui::NODE_TEXTURE_TYPE_TEXTURE_SET, (dmGui::HTextureSource)node->m_SceneData->m_TextureSet);

    if (create_bones)
    {
        CreateBones(node);
    }

    return true;

}

bool ReloadSceneResource(dmGui::HScene scene, dmGui::HNode hnode, SpineSceneResource* resource)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    if (!node || !resource || node->m_SpineScene != resource)
        return false;

    if (node->m_SceneData == resource->m_Data)
        return true;

    const dmhash_t path = node->m_SpinePath;
    dmArray<dmhash_t> skin_ids;
    CaptureSkinIds(node->m_Skin, skin_ids);
    // A pending lookup says the source had bones. Only clone_tree copied them.
    FindClonedBones(node);
    bool create_bones = !node->m_Bones.Empty();
    TrackReload<GuiSpineAnimationTrack> tracks(*node, node->m_AnimationTracks, node->m_Callbacks);
    if (!SetupNode(path, resource, node, create_bones, true))
        return false;

    dmhash_t missing;
    if (!SetSkin(node, skin_ids.Begin(), skin_ids.Size(), &missing))
        dmLogWarning("Spine skin '%s' no longer exists after scene reload", dmHashReverseSafe64(missing));

    tracks.Restore(SpineEventListener, node, [&]() {
        node->m_AnimationStateInstance->apply(*node->m_SkeletonInstance);
    });
    RebindIKTargets(node, node->m_IKTargets);
    ApplyIKTargets(node);
    node->m_SkeletonInstance->updateWorldTransform(spine::Physics_None);
    UpdateBones(node);
    return true;
}

static void* GuiClone(const dmGameSystem::CompGuiNodeContext* ctx, const dmGameSystem::CustomNodeCtx* nodectx)
{
    InternalGuiNode* src = (InternalGuiNode*)nodectx->m_NodeData;
    InternalGuiNode* dst = new InternalGuiNode();

    dst->m_GuiScene = nodectx->m_Scene;
    dst->m_GuiNode = nodectx->m_Node;
    dmSpine::GuiSpineSceneRetain(nodectx->m_Scene);
    dmSpine::GuiSpineRegisterNode(nodectx->m_Scene, nodectx->m_Node);

    // We don't get a GuiSetNodeDesc call when cloning, as we should already have the data we need in the node itself
    dst->m_Id = src->m_Id;
    dst->m_IsClone = 1;
    dst->m_AdjustMode = src->m_AdjustMode;

    if (SetupNode(src->m_SpinePath, src->m_SpineScene, dst, false))
        CloneSkin(src, dst);

    // A clone may itself be cloned before its first update. Resolve the
    // source now, then wait for clone_tree to finish copying the children.
    FindClonedBones(src);
    dst->m_FindBones = !src->m_Bones.Empty();
    dst->m_Bones.SetCapacity(src->m_Bones.Size());
    for (uint32_t i = 0; i < src->m_Bones.Size(); ++i)
    {
        // Reload can leave GUI siblings in a different order than the skeleton.
        BoneBinding binding = src->m_Bones[i];
        binding.m_Node = dmGui::INVALID_HANDLE;
        binding.m_Bone = dst->m_SkeletonInstance->getBones()[binding.m_Bone->getData().getIndex()];
        dst->m_Bones.Push(binding);
    }

    // Copy transform
    dst->m_Transform    = src->m_Transform;

    // Copy all tracks from source
    uint32_t num_tracks = src->m_AnimationTracks.Size();
    if (num_tracks > 0)
    {
        dst->m_AnimationTracks.SetCapacity(num_tracks);
        dst->m_AnimationTracks.SetSize(num_tracks);

        for (uint32_t i = 0; i < num_tracks; i++)
        {
            const GuiSpineAnimationTrack& srcTrack = src->m_AnimationTracks[i];
            GuiSpineAnimationTrack& dstTrack = dst->m_AnimationTracks[i];

            dstTrack.m_AnimationId = srcTrack.m_AnimationId;
            dstTrack.m_Playback = srcTrack.m_Playback;
            dstTrack.m_CallbackInfo = nullptr; // Don't copy callbacks
            dstTrack.m_QueuedEntry = 0;
            dstTrack.m_AnimationInstance = nullptr;

            if (srcTrack.m_AnimationId && srcTrack.m_AnimationInstance)
            {
                uint32_t index = FindAnimationIndex(dst, srcTrack.m_AnimationId);
                spine::Array<spine::Animation*>& animations = dst->m_SceneData->m_Skeleton->getAnimations();
                if (index != INVALID_ANIMATION_INDEX && index < animations.size())
                {
                    spine::Animation* animation = animations[index];
                    if (animation)
                    {
                        int loop = IsLooping(srcTrack.m_Playback);
                        dstTrack.m_AnimationInstance = &dst->m_AnimationStateInstance->setAnimation(i, *animation, loop != 0);

                        // Copy the state of the animation
                        if (dstTrack.m_AnimationInstance)
                        {
                            dstTrack.m_AnimationInstance->setTrackTime(srcTrack.m_AnimationInstance->getTrackTime());
                            dstTrack.m_AnimationInstance->setReverse(srcTrack.m_AnimationInstance->getReverse());
                            dstTrack.m_AnimationInstance->setTimeScale(srcTrack.m_AnimationInstance->getTimeScale());
                        }
                    }
                }
            }
        }
    }


    return dst;
}

static void GuiSetNodeDesc(const dmGameSystem::CompGuiNodeContext* ctx, const dmGameSystem::CustomNodeCtx* nodectx, const dmGuiDDF::NodeDesc* node_desc)
{
    InternalGuiNode* node = (InternalGuiNode*)(nodectx->m_NodeData);

    dmhash_t name_hash = 0;
    dmhash_t default_animation_id = 0;
    dmhash_t skin_id = 0;
    bool create_bones = false;
    if (!GetCustomHashProperty(nodectx->m_Scene, nodectx->m_Node, SPINE_SCENE, &name_hash) ||
        !GetCustomHashProperty(nodectx->m_Scene, nodectx->m_Node, SPINE_DEFAULT_ANIMATION, &default_animation_id) ||
        !GetCustomHashProperty(nodectx->m_Scene, nodectx->m_Node, SPINE_SKIN, &skin_id) ||
        !GetCustomBoolProperty(nodectx->m_Scene, nodectx->m_Node, SPINE_CREATE_BONES, &create_bones))
    {
        return;
    }

    SpineSceneResource* resource = (SpineSceneResource*)dmSpine::GetResource(nodectx->m_Scene, name_hash, dmSpine::SPINE_SCENE_SUFFIX);
    if (!resource) {
        dmLogError("Failed to get resource: %s", dmHashReverseSafe64(name_hash));
        return;
    }

    node->m_Id = node_desc->m_Id;
    node->m_AdjustMode = (dmGui::AdjustMode)node_desc->m_AdjustMode;

    if (!SetupNode(name_hash, resource, node, create_bones))
        return;

    if (skin_id) {
        SetSkin(node, &skin_id, 1, 0);
    }

    if (default_animation_id) {
        PlayAnimation(node, default_animation_id, dmGui::PLAYBACK_LOOP_FORWARD, 0.0f, 0.0f, 1.0f, 1, 0);
    }
}

static void GuiGetVertices(const dmGameSystem::CustomNodeCtx* nodectx, uint32_t decl_size, dmBuffer::StreamDeclaration* decl, uint32_t struct_size, dmArray<uint8_t>& vertices)
{
    InternalGuiNode* node = (InternalGuiNode*) nodectx->m_NodeData;

    if (node->m_SpineScene && node->m_SceneData != node->m_SpineScene->m_Data &&
        !ReloadSceneResource(nodectx->m_Scene, nodectx->m_Node, node->m_SpineScene))
    {
        return;
    }

    if (!node->m_SkeletonInstance)
        return;

    if (sizeof(dmSpine::GuiSpineVertex) != struct_size)
    {
        dmLogOnceError("Size of GuiSpineVertex is %u, but sizeof of gui BoxVertex is %u. Skipping GUI rendering\n", (uint32_t)sizeof(dmSpine::GuiSpineVertex), struct_size);
        return;
    }

    GuiNodeTypeContext* type_context = (GuiNodeTypeContext*) nodectx->m_TypeContext;

    //TODO: Verify the vertex declaration
    // In theory, we can check the vertex format to see which components to output
    // We currently know it's xyz-uv-rgba
    dmArray<dmSpine::GuiSpineVertex>* vbdata = (dmArray<dmSpine::GuiSpineVertex>*)&vertices;

    dmSpine::GenerateVertexData(*vbdata, node->m_SkeletonInstance, type_context->m_SkeletonRenderer, node->m_Transform, dmVMath::Vector4(1.0f));
}

// IK functions for GUI spine nodes
static void ApplyIKTargets(InternalGuiNode* node)
{
    for (uint32_t i = 0; i < node->m_IKTargets.Size(); ++i)
    {
        const GuiIKTarget& target = node->m_IKTargets[i];
        if (target.m_TargetNode == dmGui::INVALID_HANDLE)
            target.m_Constraint->getTarget().getPose().setPosition(target.m_Position.getX(), target.m_Position.getY());
        else
        {
            dmVMath::Vector4 pos = dmGui::GetNodeProperty(node->m_GuiScene, target.m_TargetNode, dmGui::PROPERTY_POSITION);
            target.m_Constraint->getTarget().getPose().setPosition(pos.getX(), pos.getY());
        }
    }
}

static void GuiUpdate(const dmGameSystem::CustomNodeCtx* nodectx, float dt)
{
    InternalGuiNode* node = (InternalGuiNode*)(nodectx->m_NodeData);

    if (node->m_SpineScene && node->m_SceneData != node->m_SpineScene->m_Data &&
        !ReloadSceneResource(nodectx->m_Scene, nodectx->m_Node, node->m_SpineScene))
    {
        return;
    }

    if (!node->m_SkeletonInstance)
        return;

// Temp fix begin!
    // since the comp_gui.cpp call dmGui::SetNodeTexture() with a null texture, we set it here again
    // Remove once the bug fix is in Defold 1.3.4
    if (node->m_FirstUpdate)
    {
        node->m_FirstUpdate = 0;
        dmGui::SetNodeTexture(node->m_GuiScene, node->m_GuiNode, dmGui::NODE_TEXTURE_TYPE_TEXTURE_SET, (dmGui::HTextureSource)node->m_SceneData->m_TextureSet);
    }
// end temp fix

    FindClonedBones(node);

    if (!node->m_AnimationStateInstance)
        return;
    float anim_dt = dt;

    // Check if any track is playing
    bool anyTrackPlaying = false;
    for (int32_t i = 0; i < node->m_AnimationTracks.Size(); i++)
    {
        if (node->m_AnimationTracks[i].m_AnimationInstance)
        {
            anyTrackPlaying = true;
            break;
        }
    }

    if (anyTrackPlaying)
    {
        UpdatePlayback(*node->m_AnimationStateInstance, anim_dt);
        node->ApplyAnimationState(node->m_AnimationTracks);
        if (!node->m_SkeletonInstance)
            return;
    }

    // Apply custom IK target poses after animation has written its pose, but
    // before constraints consume those targets during world-transform update.
    ApplyIKTargets(node);

    if (anyTrackPlaying)
    {
        node->m_SkeletonInstance->update(anim_dt);
        node->m_SkeletonInstance->updateWorldTransform(spine::Physics_Update);
    }
    else
    {
        node->m_SkeletonInstance->updateWorldTransform(spine::Physics_None);
    }

    DM_PROPERTY_ADD_U32(rmtp_SpineGuiNodes, 1);
    UpdateBones(node);
}

static dmGameObject::Result GuiNodeTypeSpineCreate(const dmGameSystem::CompGuiNodeTypeCtx* ctx, dmGameSystem::CompGuiNodeType* type)
{
    GuiNodeTypeContext* type_context = new GuiNodeTypeContext;

    type_context->m_SkeletonRenderer = new spine::SkeletonRenderer();

    dmGameSystem::CompGuiNodeTypeSetContext(type, type_context);

    dmGameSystem::CompGuiNodeTypeSetCreateFn(type, GuiCreate);
    dmGameSystem::CompGuiNodeTypeSetDestroyFn(type, GuiDestroy);
    dmGameSystem::CompGuiNodeTypeSetCloneFn(type, GuiClone);
    dmGameSystem::CompGuiNodeTypeSetUpdateFn(type, GuiUpdate);
    dmGameSystem::CompGuiNodeTypeSetGetVerticesFn(type, GuiGetVertices);
    dmGameSystem::CompGuiNodeTypeSetNodeDescFn(type, GuiSetNodeDesc);

    lua_State* L = dmGameSystem::GetLuaState(ctx);
    ScriptSpineGuiRegister(L);

    return dmGameObject::RESULT_OK;
}

static dmGameObject::Result GuiNodeTypeSpineDestroy(const dmGameSystem::CompGuiNodeTypeCtx* ctx, dmGameSystem::CompGuiNodeType* type)
{
    GuiNodeTypeContext* type_context = (GuiNodeTypeContext*)dmGameSystem::CompGuiNodeTypeGetContext(type);
    delete type_context->m_SkeletonRenderer;

    delete type_context;
    return dmGameObject::RESULT_OK;
}

static bool SetIKBinding(dmGui::HScene scene, dmGui::HNode hnode, dmhash_t constraint_id,
                         dmGui::HNode target_node, dmVMath::Point3 position)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    spine::IkConstraint* constraint = FindIKConstraint(node, constraint_id);
    if (!constraint)
        return false;
    GuiIKTarget target = {constraint_id, constraint, target_node, position};
    BindIKTarget(node->m_IKTargets, target);
    return true;
}

bool SetIKTargetPosition(dmGui::HScene scene, dmGui::HNode hnode, dmhash_t constraint_id, Vectormath::Aos::Point3 position)
{
    return SetIKBinding(scene, hnode, constraint_id, dmGui::INVALID_HANDLE, position);
}

bool SetIKTarget(dmGui::HScene scene, dmGui::HNode hnode, dmhash_t constraint_id, dmGui::HNode target_node)
{
    return SetIKBinding(scene, hnode, constraint_id, target_node, dmVMath::Point3(0, 0, 0));
}

bool ResetIKTarget(dmGui::HScene scene, dmGui::HNode hnode, dmhash_t constraint_id)
{
    InternalGuiNode* node = (InternalGuiNode*)dmGui::GetNodeCustomData(scene, hnode);
    if (!node)
        return false;

    return RemoveIKTarget(node->m_IKTargets, constraint_id);
}

} // namespace

DM_DECLARE_COMPGUI_NODE_TYPE(ComponentTypeGuiNodeSpineModelExt, "Spine", dmSpine::GuiNodeTypeSpineCreate, dmSpine::GuiNodeTypeSpineDestroy)
