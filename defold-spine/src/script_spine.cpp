#include <assert.h>

#include <dmsdk/dlib/hash.h>
#include <dmsdk/dlib/message.h>
#include <dmsdk/dlib/vmath.h>
#include <dmsdk/gameobject/script.h>

// The engine ddf formats aren't stored in the "dmsdk" folder (yet)
#include <gamesys/gamesys_ddf.h>
#include <rig/rig_ddf.h>

#include "res_spine_scene.h"
#include "spine_ddf.h"
#include "res_spine_model.h"
#include <dmsdk/gamesys/resources/res_skeleton.h>

#include "comp_spine_model.h"
#include "script_spine.h"

#include <dmsdk/sdk.h>

// Not in dmSDK yet
namespace dmScript
{
    bool GetURL(lua_State* L, dmMessage::URL* out_url);
    void PushURL(lua_State* L, const dmMessage::URL& m);
}

namespace dmSpine
{
    using namespace dmVMath;

    static const char* SPINE_MODEL_EXT = "spinemodelc";
    static const dmhash_t SPINE_MODEL_EXT_HASH = dmHashString64(SPINE_MODEL_EXT);

    const dmhash_t* CheckSkinIds(lua_State* L, int index, dmhash_t* single, uint32_t* count)
    {
        if (!lua_istable(L, index))
        {
            *single = dmScript::CheckHashOrString(L, index);
            *count = 1;
            return single;
        }

        // Any other keys, or holes, would silently drop skins
        const uint32_t size = (uint32_t)lua_objlen(L, index);
        uint32_t num_keys = 0;
        lua_pushnil(L);
        while (lua_next(L, index) != 0)
        {
            ++num_keys;
            lua_pop(L, 1);
        }
        if (num_keys != size)
            luaL_argerror(L, index, "the skins must be a list without holes or other keys");

        dmhash_t* skin_ids = (dmhash_t*)lua_newuserdata(L, size * sizeof(dmhash_t));
        for (uint32_t i = 0; i < size; ++i)
        {
            lua_rawgeti(L, index, i + 1);
            if (!dmScript::IsHash(L, -1) && lua_type(L, -1) != LUA_TSTRING)
                luaL_error(L, "skin %d in the list is a %s, expected a hash or string", (int)(i + 1), luaL_typename(L, -1));
            skin_ids[i] = dmScript::CheckHashOrString(L, -1);
            lua_pop(L, 1);
        }
        *count = size;
        return skin_ids;
    }

    /*# Spine model API documentation
     *
     * Functions and messages for interacting with the 'Spine' 2D bone
     * animation system.
     *
     * @document
     * @name Spine
     * @namespace spine
     */

     /*# [type:number] spine cursor
     *
     * The normalized animation cursor. The type of the property is number.
     *
     * If you intend to manually animate the cursor with go.animate(),
     * you should set the playback_rate of the animation to 0 so that the cursor
     * won't "run away" as you're trying to animate it.
     *
     * [icon:attention] Please note that spine events may not fire as expected when the cursor is manipulated directly.
     *
     * @name cursor
     * @property
     *
     * @examples
     *
     * How to get the normalized cursor value:
     *
     * ```lua
     * function init(self)
     *   -- Get the cursor value on component "spine"
     *   cursor = go.get("#spine", "cursor")
     *   -- Get the cursor value for the second animation track
     *   cursor = go.get("#spine", "cursor", { index = 2 })
     *   -- Set the cursor value for the second animation track
     *   go.set("#spine", "cursor", 0.0, { index = 2 })
     * end
     * ```
     *
     * How to animate the cursor from 0.0 to 1.0 using linear easing for 2.0 seconds:
     *
     * ```lua
     * function init(self)
     *   -- Set the cursor value on component "spine"
     *   go.set("#spine", "cursor", 0.0)
     *   -- Animate the cursor value
     *   go.animate("#spine", "cursor", go.PLAYBACK_LOOP_FORWARD, 1.0, go.EASING_LINEAR, 2)
     * end
     * ```
     */

     /*# [type:number] spine playback_rate
     *
     * The animation playback rate. A multiplier to the animation playback rate. The type of the property is [type:number].
     *
     * The playback_rate is a non-negative number, a negative value will be clamped to 0.
     *
     * @name playback_rate
     * @property
     *
     * @examples
     *
     * How to set the playback_rate on component "spine" to play at double the current speed:
     *
     * ```lua
     * function init(self)
     *   -- Get the current value on component "spine"
     *   playback_rate = go.get("#spine", "playback_rate")
     *   -- Set the playback_rate to double the previous value.
     *   go.set("#spine", "playback_rate", playback_rate * 2)
     *
     *   -- Get the playback_rate on the second animation track.
     *   playback_rate = go.get("#spine", "playback_rate", { index = 2 })
     *   -- Set the playback_rate to double the previous value.
     *   go.set("#spine", "playback_rate", playback_rate * 2, { index = 2 })
     * end
     * ```
     */

     /*# [type:hash] spine animation
     *
     * [mark:READ ONLY] The current animation set on the component.
     * The type of the property is [type:hash].
     *
     * @name animation
     * @property
     *
     * @examples
     *
     * How to read the current animation from a spinemodel component:
     *
     * ```lua
     * function init(self)
     *   -- Get the current animation on component "spinemodel"
     *   local animation = go.get("#spinemodel", "animation")
     *   -- Get the current animation on the second animation track
     *   local animation = go.get("#spinemodel", "animation", { index = 2 })
     * end
     * ```
     */

     /*# [type:hash|table] spine skin
     *
     * The current skin on the component. The type of the property is hash.
     * If setting the skin property the skin must be present on the spine
     * model or a runtime error is signalled.
     *
     * If the skin was set from a list of two or more skins with [ref:spine.set_skin],
     * go.get() returns a table with their hashes. The property can only be set
     * to a single skin, use [ref:spine.set_skin] to set a list.
     *
     * @name skin
     * @property
     *
     * @examples
     *
     * How to read and write the current skin from a spinemodel component:
     *
     * ```lua
     * function init(self)
     *   -- If the hero skin is set to "bruce_banner", turn him green
     *   local skin = go.get("#hero", "skin")
     *   if skin == hash("bruce_banner") then
     *     go.set("#hero", "skin", hash("green"))
     *   end
     * end
     * ```
     */

    /*# [type:hash] spine material
     *
     * The material used when rendering the spine model. The type of the property is hash.
     *
     * @name material
     * @property
     *
     * @examples
     *
     * How to set material using a script property (see [ref:resource.material])
     *
     * ```lua
     * go.property("my_material", resource.material("/material.material"))
     * function init(self)
     *   go.set("#spinemodel", "material", self.my_material)
     * end
     * ```
     */

    /*# play an animation on a spine model
     * Plays a specified animation on a spine model component with specified playback
     * mode and parameters.
     *
     * An optional completion callback function can be provided that will be called when
     * the animation has completed playing. If no function is provided,
     * a [ref:spine_animation_done] message is sent to the script that started the animation.
     *
     * [icon:attention] The callback is not called (or message sent) if the animation is
     * cancelled with [ref:spine.cancel]. The callback is called (or message sent) only for
     * animations that play with the following playback modes:
     *
     * - `go.PLAYBACK_ONCE_FORWARD`
     * - `go.PLAYBACK_ONCE_BACKWARD`
     * - `go.PLAYBACK_ONCE_PINGPONG`
     *
     * @name spine.play_anim
     * @param url [type:string|hash|url] the spine model for which to play the animation
     * @param anim_id [type:string|hash] id of the animation to play
     * @param playback [type:constant] playback mode of the animation
     *
     * - `go.PLAYBACK_ONCE_FORWARD`
     * - `go.PLAYBACK_ONCE_BACKWARD`
     * - `go.PLAYBACK_ONCE_PINGPONG`
     * - `go.PLAYBACK_LOOP_FORWARD`
     * - `go.PLAYBACK_LOOP_BACKWARD`
     * - `go.PLAYBACK_LOOP_PINGPONG`
     *
     * @param [play_properties] [type:table] optional table with properties:
     *
     * `blend_duration`
     * : [type:number] duration of a linear blend between the current and new animation.
     *
     * `offset`
     * : [type:number] the normalized initial value of the animation cursor when the animation starts playing.
     *
     * `playback_rate`
     * : [type:number] the rate with which the animation will be played. Must be positive.
     *
     * @param [callback_function] [type:function(self, message_id, message, sender)] function to call when the animation has completed or a Spine event occurred.
     *
     * `self`
     * : [type:object] The current object.
     *
     * `message_id`
     * : [type:hash] The name of the message, `"spine_animation_done"` or `"spine_event"`.
     *
     * `message`
     * : [type:table] Information for spine_animation_done:
     *
     * - [type:hash] `animation_id` - the animation that was completed.
     * - [type:constant] `playback` - the playback mode for the animation.
     * - [type:int] `track` - the index of the track that finished animating.
     *
     * : [type:table] Information for spine_event:
     *
     * - [type:hash]  `animation_id` - the animation that triggered the event.
     * - [type:hash]  `event_id`     - the event that was triggered.
     * - [type:int]   `track`        - the index of the track that issued the event.
     * - [type:float] `blend_weight` - deprecated. Always 0.
     * - [type:float] `t`            - the time at which the event occurred (seconds)
     * - [type:int]   `integer`      - a custom integer associated with the event (0 by default).
     * - [type:float] `float`        - a custom float associated with the event (0 by default)
     * - [type:hash]  `string`       - a custom string associated with the event (hash("") by default)

     * `sender`
     * : [type:url] The invoker of the callback: the spine model component.
     *
     * @examples
     *
     * The following examples assumes that the spine model has id "spinemodel".
     *
     * How to play the "jump" animation followed by the "run" animation:
     *
     * ```lua
     * local function anim_done(self, message_id, message, sender)
     *   if message_id == hash("spine_animation_done") then
     *     if message.animation_id == hash("jump") then
     *       -- open animation done, chain with "run"
     *       local properties = { blend_duration = 0.2 }
     *       spine.play_anim(sender, "run", go.PLAYBACK_LOOP_FORWARD, properties, anim_done)
     *     end
     *   elseif message_id == hash("spine_event") then
     *       pprint("spine event", message)
     *   end
     * end
     *
     * function init(self)
     *     local url = msg.url("#spinemodel")
     *     local play_properties = { blend_duration = 0.1 }
     *     -- first blend during 0.1 sec into the jump, then during 0.2 s into the run animation
     *     spine.play_anim(url, "open", go.PLAYBACK_ONCE_FORWARD, play_properties, anim_done)
     * end
     * ```
     */
    static int SpineComp_PlayAnim(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);
        int top = lua_gettop(L);

        SpineModelComponent* component = 0;
        dmMessage::URL receiver; // needed for error output
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, &receiver);

        dmhash_t anim_id = dmScript::CheckHashOrString(L, 2);
        lua_Integer playback = luaL_checkinteger(L, 3);
        lua_Integer track = 1;
        lua_Number blend_duration = 0.0, offset = 0.0, playback_rate = 1.0, alpha = 1.0;
        dmGameSystemDDF::MixBlend mix_blend = dmGameSystemDDF::MixBlend::MIX_BLEND_REPLACE;

        if (top > 3) // table with args
        {
            luaL_checktype(L, 4, LUA_TTABLE);
            lua_pushvalue(L, 4);

            lua_getfield(L, -1, "blend_duration");
            blend_duration = lua_isnil(L, -1) ? 0.0 : luaL_checknumber(L, -1);
            lua_pop(L, 1);

            lua_getfield(L, -1, "offset");
            offset = lua_isnil(L, -1) ? 0.0 : luaL_checknumber(L, -1);
            lua_pop(L, 1);

            lua_getfield(L, -1, "playback_rate");
            playback_rate = lua_isnil(L, -1) ? 1.0 : luaL_checknumber(L, -1);
            lua_pop(L, 1);

            lua_getfield(L, -1, "track");
            track = lua_isnil(L, -1) ? 1 : luaL_checkinteger(L, -1);
            lua_pop(L, 1);

            lua_getfield(L, -1, "mix_blend");
            mix_blend = lua_isnil(L, -1) ? dmGameSystemDDF::MixBlend::MIX_BLEND_REPLACE : static_cast<dmGameSystemDDF::MixBlend>(luaL_checkinteger(L, -1));
            lua_pop(L, 1);

            lua_getfield(L, -1, "alpha");
            alpha = lua_isnil(L, -1) ? 1.0 : luaL_checknumber(L, -1);
            lua_pop(L, 1);

            lua_pop(L, 1);
        }

        if (mix_blend < dmGameSystemDDF::MixBlend::MIX_BLEND_SETUP || mix_blend > dmGameSystemDDF::MixBlend::MIX_BLEND_ADD)
        {
            dmLogError("Invalid mix_blend value: '%u'", mix_blend);
            return 0;
        }

        dmScript::LuaCallbackInfo* cbk = 0x0;
        if (top > 4) // completed cb
        {
            if (lua_isfunction(L, 5))
            {
                cbk = dmScript::CreateCallback(L, 5);
            }
        }

        dmGameSystemDDF::SpinePlayAnimation msg;
        msg.m_AnimationId = anim_id;
        msg.m_Playback = playback;
        msg.m_BlendDuration = blend_duration;
        msg.m_Offset = offset;
        msg.m_PlaybackRate = playback_rate;
        msg.m_Track = track;
        msg.m_MixBlend = mix_blend;
        msg.m_Alpha = alpha;

        dmMessage::URL sender;
        dmScript::GetURL(L, &sender);
        if (!CompSpineModelPlayAnimation(component, &msg, &sender, cbk, L))
        {
            // destroy callback immediately if error happened
            if (cbk)
            {
                dmScript::DestroyCallback(cbk);
            }
            char buffer[128];
            dmLogError("Failed to run animation '%s' on component '%s'", lua_tostring(L, 2), dmScript::UrlToString(&receiver, buffer, sizeof(buffer)));
        }

        return 0;
    }

    void RunTrackCallback(dmScript::LuaCallbackInfo* cbk, const dmDDF::Descriptor* desc, const char* data, const dmMessage::URL* sender)
    {
        if (!dmScript::IsCallbackValid(cbk))
        {
            dmLogError("Spine models callback is invalid.");
            return;
        }
        lua_State* L = dmScript::GetCallbackLuaContext(cbk);
        DM_LUA_STACK_CHECK(L, 0);

        if (!dmScript::SetupCallback(cbk))
        {
            dmLogError("Failed to setup spine animation callback");
            return;
        }
        dmScript::PushHash(L, desc->m_NameHash);
        dmScript::PushDDF(L, desc, data, false);
        dmScript::PushURL(L, *sender);
        int ret = dmScript::PCall(L, 4, 0);
        (void)ret;
        dmScript::TeardownCallback(cbk);
    }

    /*# cancel all animation on a spine model
     * Cancels all running animations on a specified spine model component.
     *
     * @name spine.cancel
     * @param url [type:string|hash|url] the spine model for which to cancel the animation
     * @param [cancel_properties] [type:table] optional table with properties:
     *
     * `track`
     * : [type:number] track to cancel animation on. cancels animations on all tracks by default.
     *
     * @examples
     *
     * The following examples assumes that the spine model has id "spinemodel".
     *
     * How to cancel all animation:
     *
     * ```lua
     * function init(self)
     *   spine.cancel("#spinemodel")
     * end
     * ```
     *
     * How to cancel animation on track 2 only:
     *
     * ```lua
     * function init(self)
     *   spine.cancel("#spinemodel", { track = 2 })
     * end
     * ```
     *
     */
    static int SpineComp_Cancel(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);
        int top = lua_gettop(L);

        SpineModelComponent* component = 0;
        dmMessage::URL receiver;
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, &receiver);

        lua_Integer track = dmSpine::ALL_TRACKS;
        if (top > 1) // Options table
        {
            luaL_checktype(L, 2, LUA_TTABLE);
            lua_pushvalue(L, 2);

            lua_getfield(L, -1, "track");
            track = lua_isnil(L, -1) ? dmSpine::ALL_TRACKS : luaL_checkinteger(L, -1);
            lua_pop(L, 1);

            lua_pop(L, 1);
        }

        dmGameSystemDDF::SpineCancelAnimation msg;
        msg.m_Track = track;

        if (!CompSpineModelCancelAnimation(component, &msg))
        {
            char buffer[128];
            return DM_LUA_ERROR("Failed to cancel animations on component %s", dmScript::UrlToString(&receiver, buffer, sizeof(buffer)));
        }

        return 0;
    }

    /*# retrieve the game object corresponding to a spine model skeleton bone
     * Returns the id of the game object that corresponds to a specified skeleton bone.
     * The returned game object can be used for parenting and transform queries.
     * This function has complexity `O(n)`, where `n` is the number of bones in the spine model skeleton.
     * Game objects corresponding to a spine model skeleton bone can not be individually deleted.
     *
     * @name spine.get_go
     * @param url [type:string|hash|url] the spine model to query
     * @param bone_id [type:string|hash] id of the corresponding bone
     * @return id [type:hash] id of the game object
     * @examples
     *
     * The following examples assumes that the spine model has id "spinemodel".
     *
     * How to parent the game object of the calling script to the "right_hand" bone of the spine model in a player game object:
     *
     * ```lua
     * function init(self)
     *   local parent = spine.get_go("player#spinemodel", "right_hand")
     *   msg.post(".", "set_parent", {parent_id = parent})
     * end
     * ```
     */
    static int SpineComp_GetGO(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 1);

        SpineModelComponent* component = 0;
        dmMessage::URL receiver; // needed for error output
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, &receiver);

        dmhash_t bone_id = dmScript::CheckHashOrString(L, 2);
        dmhash_t bone_gameobject_id;
        if (!CompSpineModelGetBone(component, bone_id, &bone_gameobject_id))
        {
            char buffer[128];
            return DM_LUA_ERROR("the bone '%s' could not be found in component %s", dmHashReverseSafe64(bone_id), dmScript::UrlToString(&receiver, buffer, sizeof(buffer)));
        }

        dmScript::PushHash(L, bone_gameobject_id);
        return 1;
    }

    /*# clears a spine skin
     * Clears the current attachments and constraints on a spine skin.
     * This changes the skin for everything using the same spine scene.
     * Models already wearing it can crash, unless [ref:spine.set_skin] is called on each of them
     * right after.
     *
     * @name spine.clear_skin
     * @param url [type:string|hash|url] the spine model for which to clear a skin
     * @param spine_skin [type:string|hash] spine skin id to be cleared
     * @examples
     *
     * The following examples assumes that the spine model has id "spinemodel"
     * which has a skin "monster".
     *
     * Clear skin of a Spine model
     *
     * ```lua
     * function init(self)
     *   spine.clear_skin("#spinemodel", "monster")
     * end
     * ```
     */
    static int SpineComp_ClearSkin(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);
        int top = lua_gettop(L);

        SpineModelComponent* component = 0;
        dmMessage::URL receiver; // needed for error output
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, &receiver);

        dmhash_t skin_id = 0;
        if (!lua_isnil(L, 2))
        {
            skin_id = dmScript::CheckHashOrString(L, 2);
        }

        if (!CompSpineModelClearSkin(component, skin_id))
        {
            char buffer[128];
            return DM_LUA_ERROR("failed to clear spine skin '%s' in component %s", dmHashReverseSafe64(skin_id), dmScript::UrlToString(&receiver, buffer, sizeof(buffer)));
        }
        return 0;
    }

    /*# copies one spine skine to another
     * Copies the attachments and constraints of one spine skin on a spine model to another
     * on the same spine model.
     * This changes the skin for everything using the same spine scene.
     * Models already wearing it can crash, unless [ref:spine.set_skin] is called on each of them
     * right after. To combine skins for a single model,
     * pass a list of skins to [ref:spine.set_skin].
     *
     * @name spine.copy_skin
     * @param url [type:string|hash|url] the spine model for which to set skin
     * @param spine_skin [type:string|hash] spine skin id that will recieve the copied skin
     * @param spine_skin [type:string|hash] spine skin id that will be copied
     * @examples
     *
     * The following examples assumes that the spine model has id "spinemodel",
     * a skin "custom", and two extra skins "monster_head" and "monster_body"
     *
     * Copy the skin monster_body and then monster_head to the skin "custom",
     * then set the spinemodel to the custom skin. The attachments on custom are
     * fully copied and can be altered without affecting the attachments of monster_head
     * and monster_body.
     *
     * ```lua
     * function init(self)
     *  spine.copy_skin("#spinemodel", "custom", "monster_body")
     *  spine.copy_skin("#spinemodel", "custom", "monster_head")
     *  spine.set_skin("#spinemodel", "custom")
     * end
     * ```
     *
     * This function call does alter the recieving skin in runtime. A skin
     * that has had another skin copied to it will have both sets of attachments.
     * Setting the model to another skin and then back to the altered skin will
     * not reset the skin to its original composition.
     */
    static int SpineComp_CopySkin(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);
        int top = lua_gettop(L);

        SpineModelComponent* component = 0;
        dmMessage::URL receiver; // needed for error output
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, &receiver);

        dmhash_t skin_id_a = 0;
        if (!lua_isnil(L, 2))
        {
            skin_id_a = dmScript::CheckHashOrString(L, 2);
        }

        dmhash_t skin_id_b = 0;
        if (!lua_isnil(L, 3))
        {
            skin_id_b = dmScript::CheckHashOrString(L, 3);
        }

        if (!CompSpineModelCopySkin(component, skin_id_a, skin_id_b))
        {
            char buffer[128];
            return DM_LUA_ERROR("failed to copy spine skin '%s' to spine skin '%s' in component %s", dmHashReverseSafe64(skin_id_b), dmHashReverseSafe64(skin_id_a), dmScript::UrlToString(&receiver, buffer, sizeof(buffer)));
        }
        return 0;
    }

    /*# adds one spine skin to another
     * Adds a spine skins attachments and constraints to another spine skin on the same model
     * This changes the skin for everything using the same spine scene.
     * Models already wearing it can crash, unless [ref:spine.set_skin] is called on each of them
     * right after. To combine skins for a single model,
     * pass a list of skins to [ref:spine.set_skin].
     *
     * @name spine.add_skin
     * @param url [type:string|hash|url] the spine model for which to set skin
     * @param spine_skin [type:string|hash] spine skin id that will recieve the added skin
     * @param spine_skin [type:string|hash] spine skin id that will be added
     * @examples
     *
     * The following examples assumes that the spine model has id "spinemodel",
     * a skin "custom", and two extra skins "monster_head" and "monster_body"
     *
     * Add both the head and body skins to the custom skin and set the spinemodel to the
     * custom skin
     *
     * ```lua
     * function init(self)
     *   spine.add_skin("#spinemodel", "custom", "monster_body")
     *   spine.add_skin("#spinemodel", "custom", "monster_head")
     *   spine.set_skin("#spinemodel", "custom")
     * end
     * ```
     *
     * This function call does alter the recieving skin in runtime. A skin
     * that has had another skin added will have both sets of attachments.
     * Setting the model to another skin and then back to the altered skin will
     * not reset the skin to its original composition.
     */
    static int SpineComp_AddSkin(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);
        int top = lua_gettop(L);

        SpineModelComponent* component = 0;
        dmMessage::URL receiver; // needed for error output
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, &receiver);

        dmhash_t skin_id_a = 0;
        if (!lua_isnil(L, 2))
        {
            skin_id_a = dmScript::CheckHashOrString(L, 2);
        }

        dmhash_t skin_id_b = 0;
        if (!lua_isnil(L, 3))
        {
            skin_id_b = dmScript::CheckHashOrString(L, 3);
        }

        if (!CompSpineModelAddSkin(component, skin_id_a, skin_id_b))
        {
            char buffer[128];
            return DM_LUA_ERROR("failed to add spine skin '%s' to spine skin '%s' in component %s", dmHashReverseSafe64(skin_id_b), dmHashReverseSafe64(skin_id_a), dmScript::UrlToString(&receiver, buffer, sizeof(buffer)));
        }
        return 0;
    }

    /*# sets the spine skin
     * Sets the spine skin on a spine model.
     *
     * To combine skins, pass a list of them. If several skins have an attachment for the same
     * place in a slot, the last one in the list is used. The skins in the list aren't changed.
     *
     * @name spine.set_skin
     * @param url [type:string|hash|url] the spine model for which to set skin
     * @param spine_skin [type:string|hash|table] spine skin id, or a list of spine skin ids. An empty list or nil sets the default skin.
     * @examples
     *
     * The following examples assumes that the spine model has id "spinemodel".
     *
     * Change skin of a Spine model
     *
     * ```lua
     * function init(self)
     *   spine.set_skin("#spinemodel", "monster")
     * end
     * ```
     *
     * Combine several skins
     *
     * ```lua
     * function init(self)
     *   spine.set_skin("#spinemodel", { "monster_body", "monster_head", "hat" })
     * end
     * ```
     *
     * Change back to default skin of a Spine model
     *
     * ```lua
     * function init(self)
     *   spine.set_skin("#spinemodel", nil)
     * end
     * ```
     */
    static int SpineComp_SetSkin(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);
        int top = lua_gettop(L);

        SpineModelComponent* component = 0;
        dmMessage::URL receiver; // needed for error output
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, &receiver);

    //TODO: Use top to check if there is an argument there?
        dmhash_t skin_id;
        uint32_t count = 0;
        const dmhash_t* skin_ids = 0;
        if (!lua_isnil(L, 2))
            skin_ids = CheckSkinIds(L, 2, &skin_id, &count);

        dmhash_t missing = 0;
        bool result = CompSpineModelSetSkin(component, skin_ids, count, &missing);
        lua_settop(L, top);
        if (!result)
        {
            char buffer[128];
            return DM_LUA_ERROR("failed to set spine skin '%s' in component %s", dmHashReverseSafe64(missing), dmScript::UrlToString(&receiver, buffer, sizeof(buffer)));
        }
        return 0;
    }

    /*# sets an attachment to a slot
     * Sets an attachment to a slot
     *
     * @name spine.set_attachment
     * @param url [type:string|hash|url] the spine model for which to set skin
     * @param slot [type:string|hash] slot name
     * @param attachment [type:string|hash] attachment name. May be nil.
     * @examples
     *
     * The following examples assumes that the spine model has id "spinemodel".
     *
     * Change only part of the Spine model to a different skin.
     *
     * ```lua
     * function character_smile(self)
     *   spine.set_attachment("#spinemodel", "mouth", "mouth-smile")
     * end
     * ```
     *
     * Change back to default attachment
     *
     * ```lua
     * function character_smile(self)
     *   spine.set_attachment("#spinemodel", "mouth", nil)
     * end
     * ```
     */
    static int SpineComp_SetAttachment(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);
        int top = lua_gettop(L);

        SpineModelComponent* component = 0;
        dmMessage::URL receiver; // needed for error output
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, &receiver);

        dmhash_t slot_id = dmScript::CheckHashOrString(L, 2);

    //TODO: Use top to check if there is an argument there?
        dmhash_t attachment_id = 0;
        if (!lua_isnil(L, 3))
            attachment_id = dmScript::CheckHashOrString(L, 3);

        if (!CompSpineModelSetAttachment(component, slot_id, attachment_id))
        {
            char buffer[128];
            dmScript::UrlToString(&receiver, buffer, sizeof(buffer));
            if (attachment_id) {
                return DM_LUA_ERROR("failed to set attachment '%s' to slot '%s' in component %s", dmHashReverseSafe64(attachment_id), dmHashReverseSafe64(slot_id), buffer);
            } else {
                return DM_LUA_ERROR("failed to reset attachment in slot '%s' in component %s", dmHashReverseSafe64(slot_id), buffer);
            }
        }
        return 0;
    }

    /*# set the tint applied to the attachments of a slot
     *
     * Sets a color applied as a tint to the attachment of a slot
     *
     * @name spine.set_slot_color
     * @param url [type:string|hash|url] the spine model containing the object
     * @param slot [type:string|hash] id of targeted slot
     * @param color [type:vector4] target color
     * @examples
     *
     * The following example assumes that the spine model has id "spinemodel".
     *
     * How to set the tint of attachment in a slot
     *
     * ```lua
     * function init(self)
     *   local color = vmath.vector4(0, 0, 1,1)
     *   spine.set_slot_color("player#spinemodel", "front-fist", color)
     * end
     * ```
     */
    static int SpineComp_SetSlotColor(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);
        int top = lua_gettop(L);

        SpineModelComponent* component = 0;
        dmMessage::URL receiver; // needed for error output
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, &receiver);

        dmhash_t slot_id = dmScript::CheckHashOrString(L, 2);

        Vectormath::Aos::Vector4* color =  dmScript::CheckVector4(L, 3);

        if (!CompSpineModelSetSlotColor(component, slot_id, color))
        {
            char buffer[128];
            dmScript::UrlToString(&receiver, buffer, sizeof(buffer));
            return DM_LUA_ERROR("failed to set color in slot '%s' in component %s", dmHashReverseSafe64(slot_id), buffer);
        }
        return 0;
    }

    /*# set the target position of an IK constraint object
     *
     * Sets a static (vector3) target position of an inverse kinematic (IK) object.
     *
     * @name spine.set_ik_target_position
     * @param url [type:string|hash|url] the spine model containing the object
     * @param ik_constraint_id [type:string|hash] id of the corresponding IK constraint object
     * @param position [type:vector3] target position
     * @examples
     *
     * The following example assumes that the spine model has id "spinemodel".
     *
     * How to set the target IK position of the right_hand_constraint constraint object of the player object
     *
     * ```lua
     * function init(self)
     *   local pos = vmath.vector3(1, 2, 3)
     *   spine.set_ik_target_position("player#spinemodel", "right_hand_constraint", pos)
     * end
     * ```
     */
    static int SpineComp_SetIKTargetPosition(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);

        SpineModelComponent* component = 0;
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, 0);

        dmhash_t ik_constraint_id = dmScript::CheckHashOrString(L, 2);
        Vectormath::Aos::Vector3* position = dmScript::CheckVector3(L, 3);

        if (!CompSpineModelSetIKTargetPosition(component, ik_constraint_id, 1.0f, (Point3)*position))
        {
            return DM_LUA_ERROR("the IK constraint target '%s' could not be found", dmHashReverseSafe64(ik_constraint_id));
        }

        return 0;
    }

    /*# set the IK constraint object target position to follow position of a game object
     *
     * Sets a game object as target position of an inverse kinematic (IK) object. As the
     * target game object's position is updated, the constraint object is updated with the
     * new position.
     *
     * @name spine.set_ik_target
     * @param url [type:string|hash|url] the spine model containing the object
     * @param ik_constraint_id [type:string|hash] id of the corresponding IK constraint object
     * @param target_url [type:string|hash|url] target game object
     * @examples
     *
     * The following example assumes that the spine model has id "spinemodel".
     *
     * How to set the target IK position of the right_hand_constraint constraint object of the player object
     * to follow the position of game object with url "some_game_object"
     *
     * ```lua
     * function init(self)
     *   spine.set_ik_target("player#spinemodel", "right_hand_constraint", "some_game_object")
     * end
     * ```
     */
    static int SpineComp_SetIKTarget(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);

        dmMessage::URL target_url;
        SpineModelComponent* component = 0;
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, &target_url);

        dmhash_t ik_constraint_id = dmScript::CheckHashOrString(L, 2);

        dmMessage::URL sender;
        dmMessage::URL target;
        dmScript::ResolveURL(L, 3, &target, &sender);
        // if (target.m_Socket != dmGameObject::GetMessageSocket(collection))
        // {
        //     return luaL_error(L, "spine.set_ik_target can only use instances within the same collection.");
        // }
        // dmGameObject::HInstance target_instance = dmGameObject::GetInstanceFromIdentifier(collection, target.m_Path);
        // if (target_instance == 0)
        //     return luaL_error(L, "Could not find any instance with id '%s'.", dmHashReverseSafe64(target.m_Path));

        if (!CompSpineModelSetIKTargetInstance(component, ik_constraint_id, 1.0f, target.m_Path))
        {
            char str[128];
            return DM_LUA_ERROR("the IK constraint target '%s' could not be found", dmScript::GetStringFromHashOrString(L, 2, str, sizeof(str)));
        }

        return 0;
    }

    /*# reset the IK constraint target position to default of a spinemodel
     *
     * Resets any previously set IK target of a spine model, the position will be reset
     * to the original position from the spine scene.
     *
     * @name spine.reset_ik_target
     * @param url [type:string|hash|url] the spine model containing the object
     * @param ik_constraint_id [type:string|hash] id of the corresponding IK constraint object
     * @examples
     *
     * The following example assumes that the spine model has id "spinemodel".
     *
     * A player no longer has an item in hand, that previously was controlled through IK,
     * let's reset the IK of the right hand.
     *
     * ```lua
     * function player_lost_item(self)
     *   spine.reset_ik_target("player#spinemodel", "right_hand_constraint")
     * end
     * ```
     */
    static int SpineComp_ResetIK(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);

        SpineModelComponent* component = 0;
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, 0);

        dmhash_t ik_constraint_id = dmScript::CheckHashOrString(L, 2);

        if (!CompSpineModelResetIKTarget(component, ik_constraint_id))
        {
            char str[128];
            return DM_LUA_ERROR("the IK constraint target '%s' could not be found", dmScript::GetStringFromHashOrString(L, 2, str, sizeof(str)));
        }

        return 0;
    }

    /*# reset a shader constant for a spine model
     * Resets a shader constant for a spine model component.
     * The constant must be defined in the material assigned to the spine model.
     * Resetting a constant through this function implies that the value defined in the material will be used.
     * Which spine model to reset a constant for is identified by the URL.
     *
     * @name spine.reset_constant
     * @param url [type:string|hash|url] the spine model that should have a constant reset
     * @param constant [type:string|hash] name of the constant
     * @examples
     *
     * The following examples assumes that the spine model has id "spinemodel" and that the default-material in builtins is used, which defines the constant "tint".
     * If you assign a custom material to the sprite, you can reset the constants defined there in the same manner.
     *
     * How to reset the tinting of a spine model:
     *
     * ```lua
     * function init(self)
     *   spine.reset_constant("#spinemodel", "tint")
     * end
     * ```
     */
    static int SpineComp_ResetConstant(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);

        SpineModelComponent* component = 0;
        dmMessage::URL receiver;
        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, &receiver);

        dmhash_t name_hash = dmScript::CheckHashOrString(L, 2);

        dmGameSystemDDF::ResetConstant msg;
        msg.m_NameHash = name_hash;

        if (!CompSpineModelResetConstant(component, &msg))
        {
            char str[128];
            return DM_LUA_ERROR("the material constant '%s' could not be found in component '%s'", dmHashReverseSafe64(name_hash), dmScript::UrlToString(&receiver, str, sizeof(str)));
        }
        return 0;
    }

    /*# apply a physics-based translation to a Spine model
    *
    * Applies a translation vector to the Spine model through the physics system.
    * This function influences the physical simulation.
    *
    * @name spine.physics_translate
    * @param url [type:string|hash|url] the Spine model component to translate
    * @param translation [type:vector3] the translation vector to apply
    * @examples
    *
    * The following example applies a translation vector to a Spine model with the id "spinemodel":
    *
    * ```lua
    * function init(self)
    *     local offset = vmath.vector3(10, 0, 0)
    *     spine.physics_translate("player#spinemodel", offset)
    * end
    * ```
    */
    static int SpineComp_PhysicsTranslate(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);

        SpineModelComponent* component = 0;

        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, 0);
        Vectormath::Aos::Vector3* translation = dmScript::CheckVector3(L, 2);

        CompSpineModelPhysicsTranslate(component, (Point3)*translation);

        return 0;
    }

    /*# apply a physics-based rotation to a Spine model
    *
    * Applies a rotation to the Spine model through the physics system.
    * This function influences the physical simulation by rotating around a specified point.
    *
    * @name spine.physics_rotate
    * @param url [type:string|hash|url] the Spine model component to rotate
    * @param center [type:vector3] the center point around which to rotate
    * @param degrees [type:number] the rotation angle in degrees
    * @examples
    *
    * The following example applies a rotation to a Spine model with the id "spinemodel":
    *
    * ```lua
    * function init(self)
    *     -- Rotate 45 degrees around the point (10, 5, 0)
    *     spine.physics_rotate("player#spinemodel", vmath.vector3(10, 5, 0), 45)
    * end
    * ```
    */
    static int SpineComp_PhysicsRotate(lua_State* L)
    {
        DM_LUA_STACK_CHECK(L, 0);

        SpineModelComponent* component = 0;

        dmScript::GetComponentFromLua(L, 1, SPINE_MODEL_EXT, 0, (void**)&component, 0);
        Vectormath::Aos::Vector3* center = dmScript::CheckVector3(L, 2);
        float degrees = luaL_checknumber(L, 3);

        CompSpineModelPhysicsRotate(component, (Point3)*center, degrees);

        return 0;
    }

    static const luaL_reg SPINE_COMP_FUNCTIONS[] =
    {
            {"set_slot_color",          SpineComp_SetSlotColor},
            {"copy_skin",               SpineComp_CopySkin},
            {"clear_skin",              SpineComp_ClearSkin},
            {"add_skin",                SpineComp_AddSkin},
            {"play_anim",               SpineComp_PlayAnim},
            {"cancel",                  SpineComp_Cancel},
            {"get_go",                  SpineComp_GetGO},
            {"set_skin",                SpineComp_SetSkin},
            {"set_attachment",          SpineComp_SetAttachment},
            {"set_ik_target_position",  SpineComp_SetIKTargetPosition},
            {"set_ik_target",           SpineComp_SetIKTarget},
            {"reset_ik_target",         SpineComp_ResetIK},
            {"reset_constant",          SpineComp_ResetConstant},
            {"physics_translate",       SpineComp_PhysicsTranslate},
            {"physics_rotate",          SpineComp_PhysicsRotate},
            {0, 0}
    };

    void ScriptSpineGoRegister(lua_State* L)
    {
        luaL_register(L, "spine", SPINE_COMP_FUNCTIONS);

        lua_pushinteger(L, dmGameSystemDDF::MixBlend::MIX_BLEND_SETUP);
        lua_setfield(L, -2, "MIX_BLEND_SETUP");

        lua_pushinteger(L, dmGameSystemDDF::MixBlend::MIX_BLEND_FIRST);
        lua_setfield(L, -2, "MIX_BLEND_FIRST");

        lua_pushinteger(L, dmGameSystemDDF::MixBlend::MIX_BLEND_REPLACE);
        lua_setfield(L, -2, "MIX_BLEND_REPLACE");

        lua_pushinteger(L, dmGameSystemDDF::MixBlend::MIX_BLEND_ADD);
        lua_setfield(L, -2, "MIX_BLEND_ADD");

        lua_pop(L, 1);
    }
}
