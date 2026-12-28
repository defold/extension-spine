#ifndef DM_GAMESYS_SCRIPT_SPINE_H
#define DM_GAMESYS_SCRIPT_SPINE_H

#include <stdint.h>
#include <dmsdk/dlib/hash.h>

namespace dmSpine
{
    void ScriptSpineGoRegister(struct lua_State* L);

    // Gets the skins from a name (string or hash) or a list of names, or raises a Lua error.
    // A single name is stored in `single`. A list is stored in a userdata that is left on the stack, and must be popped after use.
    const dmhash_t* CheckSkinIds(struct lua_State* L, int index, dmhash_t* single, uint32_t* count);
}

#endif // DM_GAMESYS_SCRIPT_SPINE_H
