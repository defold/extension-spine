---
title: Spine animation in Defold
brief: This manual explains how to bring Spine animations from _Spine_ into Defold.
---

# Spine animation

### **Current Spine Runtime Version Supported: 4.3.xx**

_Spine_ is a third party animation tool by Esoteric Software. Spine animation provides 2D _skeletal animation_ support (see http://en.wikipedia.org/wiki/Skeletal_animation). This is a fundamentally different technique from [flipbook animations](/manuals/flipbook-animation) that is closer to cutout animation. In cutout animation separate pieces of the animated object (e.g body parts, eyes, mouth etc) are moved individually between each frame. Spine animation let you build an invisible, virtual skeleton consisting of a hierarchy of interconnected _bones_. This skeleton, or _rig_, is then animated and individual images are attached to the bones. Defold supports animations exported in Spine's [JSON](https://esotericsoftware.com/spine-json-format) and [binary](https://esotericsoftware.com/spine-binary-format) skeleton data formats. Skeletal animation is very smooth since the engine can interpolate the location of each bone for each frame. It is particularly useful to animate characters and animals, but works very well for other types of objects, like ropes, vehicles or foliage.

  ![Spine animation](spine_animation.png){.inline}
  ![Run loop](frog_runloop.gif){.inline}


## Requirements

The Spine 4.3 extension requires Defold 1.14.4 or later.

### Installation
To use this library in your Defold project, add the needed version URL to your game.project dependencies from [Releases](https://github.com/defold/extension-spine/releases):


![Releases](releases.png){.inline}


## Migration guide

Spine animations used to be part of the main Defold engine. Starting with Defold version 1.2.193 Spine animations have been moved from the engine into a Defold extension. To upgrade to the new version you need to make a few changes to your project.

### Spine content

* The file suffix for JSON data is `.spinejson`
    - Set this as the output suffix in the Spine Editor

* Update the Spine source files to the supported version
    - The runtime is based on Spine 4.3.xx

    - NOTE: Re-export JSON and binary skeletons with Spine 4.3. The 4.3 runtime rejects 4.2 exports.

* Update the `.spinescene` files in the project replacing the `.json` reference to the corresponding `.spinejson` file

    * Either manually update your `.spinescene` files in the editor

    * Use search-and-replace in a text editor

    * Use this [python3 script](./defold-spine/misc/migrate.py) to update do the search and replace for you. The script only replaces
    the suffix from `.json` to `.spinejson`:

        `<project root>: python3 ./defold-spine/misc/migrate.py`

    * TIP: It's easiest if the new files has the same name and casing as the old files!

* Update any materials if you've made your custom spine materials

    * The materials + shaders now live in the `extension-spine`

    * The material now uses the `world_view_proj` matrix for transforming the vertices

### GameObject

* `spine.set_skin(url, name)` now takes one argument, the name of the skin

    - The new `spine.set_attachment(url, slot, attachment)` allows you to set an attachment to a slot

* `spine.play_anim()` etc are now synchronous.

* If a callback is set to `spine.play_anim()` it will now receive _all_ spine events (e.g. foot steps etc)


### GUI

* The Lua callbacks have a new signature, to make them more consistent with the game object callbacks

```lua
local function spine_callback(self, node, message_id, message)
    pprint("SPINE CALLBACK", node, message_id, message)
end
```

* GUI Spine completion and event notifications are delivered only through the callback passed to `gui.play_spine_anim()`. If no callback is supplied, the animation still plays, but no completion or event notification is sent.




## Concepts

*Spine data file*
: This file contains the skeleton, image slot names, skins and animation data. Export it from Spine as JSON (`.spinejson`) or binary (`.skel`). No images are embedded in this file.

*Spine scene*
: The Defold resource tying together the Spine data file and the Defold image atlas file that is used to fill bone slots with graphics.

*Spine model*
: The _SpineModel_ component is put in a game object to bring the graphics and animation to the screen. The component contains the skeleton game object hierarchy, which animation to play, what skin to use and it also specifies the material used for rendering the model.

*Spine Node*
: If using Spine animation in a GUI scene, use Spine GUI nodes instead of Spine model components. See the [GUI documentation below](#gui-spine) to learn more.


## Animation tools

The Spine JSON and binary data formats that Defold supports can be created by Esoteric Software's _Spine_ software.

_Spine_ is available from [Esoteric Software](http://esotericsoftware.com).

The Spine editor's major and minor version used for export must match the supported Spine runtime version shown above. This applies to both JSON and binary exports.

![Spine](spine.png)


## Importing a Spine character and animations

When you have a model and animations that you have created in Spine, the process of importing them into Defold is straightforward:

- Export the animation data as JSON or binary. Use `.spinejson` for JSON and `.skel` for binary.
- Put the exported data file somewhere in your project hierarchy.
- Put all images associated with the model somewhere in your project hierarchy.
- Create an _Atlas_ file and add all the images to it. (See [2D graphics documentation](/manuals/2dgraphics) for details on how to create an atlas and below for some caveats)

![Export JSON or binary data from Spine](spine_json_export.png)

When you have the animation data and image files imported and set up in Defold, you need to create a _Spine scene_ resource file:

- Create a new _Spine scene_ resource file (Select <kbd>New ▸ Spine Scene File</kbd> from the main menu)
- The new file opens in the spine scene editor.
- Set the *Properties*.

![Setup the Spine Scene](spinescene.png)

Spine Data
: The Spine data file to use as the source for bone and animation data. The file must use `.spinejson` for JSON data or `.skel` for binary data.

Atlas
: The atlas containing images named corresponding to the Spine data file.


## Project configuration

The *game.project* file has a few [project settings](/manuals/project-settings#spine) related to spine models.


## Creating Spine model components

Select a game object to hold the new component:

Either create the component in-place (<kbd>right click</kbd> the game object and select <kbd>Add Component ▸ Spine Model</kbd>)

Or create it on file first (<kbd>right click</kbd> a location in the *Assets* browser, then select <kbd>New... ▸ Spine Model</kbd> from the context menu), then add the file to the game object by <kbd>right clicking</kbd> the game object and selecting <kbd>Add Component File</kbd>).


### Spine model properties

Apart from the properties *Id*, *Position* and *Rotation* the following component specific properties exist:

*Spine scene*
: Set this to the Spine scene file you created earlier.

*Blend Mode*
: If you want a blend mode other than the default `Alpha`, change this property.

*Material*
: If you need to render the model with a custom material, change this property.

*Default animation*
: Set this to the animation you want the model to start with.

*Skin*
: If your model has skins, select the one you want it to start with.

*Create Go Bones*
: Check this to create bones that can be accessed at runtime.

*Playback Rate*
: Set this to change the animation playback rate.

*Offset*
: Set this to change how far into the animation to start. A value of 0 means that the animation will start from the beginning while a value of 0.5 will start the animation halfway from start to finish.


You should now be able to view your Spine model in the editor:

![Spine model in editor](spinemodel.png)


#### Blend modes
:[blend-modes](../shared/blend-modes.md)


### Runtime manipulation
You can manipulate spine models in runtime through a number of different functions and properties (refer to the [API docs for usage](/extension-spine/spine_api/)).


#### Changing properties

A spine model also has a number of different properties that can be manipulated using `go.get()` and `go.set()`:

`animation`
: The current model animation (`hash`) (READ ONLY). You change animation using `spine.play_anim()` (see [Playing Animations](#playing-animations)).

`cursor`
: The normalized animation cursor (`number`).

`material`
: The spine model material (`hash`). You can change this using a material resource property and `go.set()`. Refer to the [API reference for an example](/extension-spine/spine_api/#material).

`playback_rate`
: The animation playback rate (`number`).

`skin`
: The current skin on the component (`hash`). If the skin was set from two or more skins, `go.get()` returns a table with their hashes. `go.set()` only takes a single skin, use `spine.set_skin()` to set several. See [Combining skins](#combining-skins).


`spine_scene`
: The current spine scene of the spine component. If it gets replaced via `go.set()`, the bones will be created one frame later.


#### Combining skins

To dress a model in parts from several skins, pass a list of skins to `spine.set_skin()`:

```lua
spine.set_skin("#spinemodel", { "body", "shirt_blue", "hat" })
```

If several skins have an attachment for the same place in a slot, the last one in the list is used. The skins in the list aren't changed, so other models that use the same spine scene can wear something else.

A list of two or more skins creates a separate skin that belongs to the model. It's freed when the model changes skin or spine scene, or is deleted. If you change one of the skins in the list later, for example with `spine.add_skin()`, call `spine.set_skin()` again to update the model.

The table returned by `go.get("#spinemodel", "skin")` can be passed back to `spine.set_skin()`.

Spine nodes in a GUI work the same way, using `gui.set_spine_skin()` and `gui.get_spine_skin()`.


### Material constants

{% include shared/material-constants.md component='spine' variable='tint' %}

`tint`
: The color tint of the spine model (`vector4`). The vector4 is used to represent the tint with x, y, z, and w corresponding to the red, green, blue and alpha tint.

Slot, skeleton and attachment colors have 8 bits per channel, and values outside 0 to 1 are clamped. This doesn't apply to `tint`.


### Custom vertex shaders

Spine models use a 28-byte vertex with `position` (float3), `texcoord0` (normalized unsigned short2), `color` and `darkcolor` (normalized RGBA8), and `page_index` (float). Declare both colors as `vec4`. Read the dark tint from `darkcolor.rgb`. Its alpha channel is always 1.

Both colors are unpremultiplied. The default vertex shader in `/defold-spine/assets/spine.vp` multiplies both RGB values by `color.a` once. GUI Spine nodes use the engine's GUI vertex format.

### The bone hierarchy

The individual bones in the Spine skeleton are represented internally as game objects. In the *Outline* view of the Spine model component, the full hierarchy is visible. You can see each bone's name and its place in the skeleton hierarchy.

![Spine model hierarchy](spine_bones.png)

With the bone name at hand, you are able to retrieve the instance id of the bone in runtime. The function [`spine.get_go()`](/extension-spine/spine_api#spine.get_go) returns the id of the specified bone and you can, for instance, child other game objects under the animated game object:

```lua
-- Attach pistol game object to the hand of the heroine
local hand = spine.get_go("heroine#spinemodel", "front_hand")
msg.post("pistol", "set_parent", { parent_id = hand })
```




## Playing animations

To run animations on your model, simply call the [`spine.play_anim()`](/extension-spine/spine_api#spine.play_anim) function:

```lua
local function anim_done(self, message_id, message, sender)
    if message_id == hash("spine_animation_done") then
      -- the animation is done, do something useful...
    end
end

function init(self)
    -- Play the "walk" animation on component "spinemodel" and blend against previous
    -- animation for the first 0.1 seconds, then call callback.
    local anim_props = { blend_duration = 0.1 }
    spine.play_anim("#spinemodel", "run", go.PLAYBACK_LOOP_FORWARD, anim_props, anim_done)
end
```

![Spine model in game](spine_ingame.png)

::: sidenote
The callback function will be called when the animation has played to the end. The function is never called for looping animations, nor when an animation is manually canceled via `spine.cancel()`. The callback can be used to trigger events on animation completion or to chain multiple animations together.
:::


### Cursor animation

In addition to using the `spine.play_anim()` to advance a spine animation, *Spine Model* components expose a "cursor" property that can be manipulated with `go.animate()` (more about [property animations](/manuals/property-animation)):

```lua
-- Set the animation on the spine model but don't run it.
spine.play_anim("#spinemodel", "run_right", go.PLAYBACK_NONE, anim_props, cb)

-- Set the cursor to position 0
go.set("#spinemodel", "cursor", 0)

-- Tween the cursor slowly between 0 and 1 pingpong with in-out quad easing.
go.animate("#spinemodel", "cursor", go.PLAYBACK_LOOP_PINGPONG, 1, go.EASING_INOUTQUAD, 6)
```

::: important
When tweening or setting the cursor, timeline events may not fire as expected.
:::


### Timeline events

Spine animations can trigger timed events at precise moments. They are very useful for events that should take place in sync with your animation, like playing footstep sounds, spawning particle effects, attaching or detaching objects to the bone hierarchy or anything else you would like to happen.

Events are added in the Spine software and are visualized on the playback timeline:

![Spine events](spine_events.png)

Each event is referenced with a name identifier ("bump" in the example above) and each event instance on the timeline can contain additional information:

Integer
: A numerical value expressed as an integer.

Float
: A floating point numerical value.

String
: A string value.

When the animation plays and events are encountered, `spine_event` callbacks are sent back to the callback function provided with `spine.play_anim()` or `gui.play_spine_anim()`. Game object callbacks use the signature `function(self, message_id, message, sender)`, while GUI callbacks use `function(self, node, message_id, message)`. The message data contains the custom numbers and strings embedded in the event, as well as a few additional fields that are sometimes useful:

`t`
: The number of seconds passed since the first frame of the animation.

`animation_id`
: The animation name, hashed.

`track`
: The track index of the animation.

`blend_weight`
: Deprecated. Always 0.

`string`
: The provided string value, hashed.

`float`
: The provided floating point numerical value.

`integer`
: The provided integer numerical value.

`event_id`
: The event identifier, hashed.


```lua
local function anim_done(self, message_id, message, sender)
  if message_id == hash("spine_animation_done") then
    if message.animation_id == hash("jump") then
      -- open animation done, chain with "run"
      local properties = { blend_duration = 0.2 }
      spine.play_anim(sender, "run", go.PLAYBACK_LOOP_FORWARD, properties, anim_done)
    end
  elseif message_id == hash("spine_event") then
      pprint("spine event", message)
  end
end
function init(self)
    local url = msg.url("#spinemodel")
    local play_properties = { blend_duration = 0.1 }
    -- first blend during 0.1 sec into the jump, then during 0.2 s into the run animation
    spine.play_anim(url, "open", go.PLAYBACK_ONCE_FORWARD, play_properties, anim_done)
end
```

### MixBlend Modes

Animations can be played using different `spine.MIX_BLEND_*` modes, specified by the `mix_blend` field in the `play_properties` table, which is passed as the optional fourth argument to the `spine.play_anim` function. This value is ignored for animations on the first track and defaults to `spine.MIX_BLEND_REPLACE` for all other tracks.

On higher tracks, `spine.MIX_BLEND_ADD` adds animation offsets to the underlying pose.
`spine.MIX_BLEND_SETUP` uses the setup pose as the blend source.
`spine.MIX_BLEND_FIRST` and `spine.MIX_BLEND_REPLACE` both use Spine 4.3's
automatic blend source for each timeline.

### Hot reloading a Spine scene

Spine models and GUI nodes resume matching animations at their current cursors and blend weights. Spine chooses each bone's rotation direction again at reload time. If you reload during a crossfade or a partially weighted animation, a bone may turn in a different direction or jump to a different angle.

## Playback Modes

Animations can be played either once or in a loop. How the animation plays is determined by the playback mode:

* go.PLAYBACK_NONE
* go.PLAYBACK_ONCE_FORWARD
* go.PLAYBACK_ONCE_BACKWARD
* go.PLAYBACK_ONCE_PINGPONG
* go.PLAYBACK_LOOP_FORWARD
* go.PLAYBACK_LOOP_BACKWARD
* go.PLAYBACK_LOOP_PINGPONG

The pingpong modes run the animation first forward, then backward.



## Creating Spine GUI nodes

First you have to import the animation data and set up a Spine Scene resource (see above).

Second, the contents of your Spine Scene resource must be available in your GUI scene. Add it by <kbd>right-clicking</kbd> the *Spine Scenes* section of the scene in the *Outline* and select <kbd>Add ▸ Spine Scenes...</kbd>. Choose the Spine Scenes (one or more) you wish to use in the scene.

![Add Spine Scene](gui_add.png)

Third, create a Spine node by <kbd>right clicking</kbd> the *Nodes* section of the *Outline* and selecting <kbd>Add ▸ Spine</kbd>).

![New spine node](gui_new_node.png)

The new node is automatically selected. Make sure to set its properties:

Spine Scene
: The Spine Scene to use as a data source for this node.

Spine Default Animation
: The animation to automatically start playing when the scene is initialized.

Skin
: The skin to use for the animation when the scene is initialized.

Create Bones
: When enabled, creates individual GUI nodes for each Spine bone under the Spine node. This allows parenting other GUI nodes to bones and using functions such as [`gui.get_spine_bone()`](/extension-spine/gui_api#gui.get_spine_bone).

- Default for new nodes: Off. Keeps node count low and improves performance.
- Note: If disabled, functions that require per-bone GUI nodes (e.g. `gui.get_spine_bone`, addressing nodes as `spine_node_id/bone_name`) will not work.


### Runtime animation control

Spine nodes can be controlled in runtime through script. To start an animation on a node, simply call the [`gui.play_spine_anim()`](/extension-spine/gui_api/#gui.play_spine_anim:node-animation_id-playback-[play_properties]-[callback_function]) function:

```lua
local function spine_callback(self, node, message_id, message)
    if message_id == hash("spine_animation_done") then
        print("Animation done!")
    elseif message_id == hash("spine_event") then
        pprint("Spine event", message)
    end
end

local catnode = gui.get_node("cat_node")
local play_properties = { blend_duration = 0.3, offset = 0, playback_rate = 1 }
gui.play_spine_anim(catnode, hash("run"), gui.PLAYBACK_ONCE_FORWARD, play_properties, spine_callback)
```

Use one of the following playback modes to control animation playback:

* gui.PLAYBACK_NONE
* gui.PLAYBACK_ONCE_FORWARD
* gui.PLAYBACK_ONCE_BACKWARD
* gui.PLAYBACK_ONCE_PINGPONG
* gui.PLAYBACK_LOOP_FORWARD
* gui.PLAYBACK_LOOP_BACKWARD
* gui.PLAYBACK_LOOP_PINGPONG

### GUI spine_scene overrides

Define aliases in the `.gui` via `resources { name: "<alias>" path: "...spinescene" }`. You can then update which spinescene an alias points to, or set a node’s scene directly.

- Using `go.set` (scene-wide alias override):
```lua
-- Build a dynamic spinescene
local alias = "my_gui_scene" -- must exist as a GUI resource alias
 local atlat_path = "/dyn/my_atlas.a.texturesetc"
    local atlas_resource = resource.create_atlas(atlat_path, {
        texture = texture_path,
        animations = atlas_data.animations,
        geometries = atlas_data.geometries
    })
local scene = resource.create_spinescene("/dyn/squirrel.spinescenec", {
  spine_data = sys.load_resource("/custom_res/squirrel.spinejson"),
  atlas_path = atlat_path
})
-- Remap alias -> scene for the GUI component; all nodes using this alias update
go.set("/gui#gui_comp", "spine_scene", scene, { key = alias })
-- It's posisble to set from gui component itself as well:
-- gui.set(msg.url(), "spine_scene", scene, { key = alias })
```

- Using `gui.set_spine_scene` (per-node):
```lua
local node = gui.get_node("spine_node_anim")
local alias = "my_gui_scene"  -- or a variable with another alias
gui.set_spine_scene(node, alias)
```

Notes:
- Alias overrides propagate immediately to registered Spine GUI nodes using that alias.
- Overrides are scoped per GUI scene and cleaned up when the scene unloads.


### GUI node bone hierarchy

The individual bones in the Spine skeleton can be accessed as GUI nodes. The nodes are named according to their names in the Spine setup.

Note: Access to per-bone GUI nodes requires the Spine node’s Create Bones option to be enabled.

![Spine bone names](bone.png)

For instance, to attach another node to an existing bone node, fetch the bone node by name with [`gui.get_spine_bone()`](/extension-spine/gui_api#gui.get_spine_bone) and attach the child to it:

```lua
-- Attach a text node to the tail of the cat
local cat = gui.get_node("cat_node")
local textnode = gui.new_text_node(vmath.vector3(400, 0, 0), "Hello tail!")
local tail = gui.get_spine_bone(cat, "tail")
gui.set_parent(textnode, tail)
```

Bones are also accessible through [`gui.get_node()`](/ref/gui#gui.get_node), by the bone name prefixed by the name of the name of the Spine node and a slash (`/`):

```lua
-- Attach a text node to the tail of the cat
local textnode = gui.new_text_node(vmath.vector3(400, 0, 0), "Hello tail!")
local tail = gui.get_node("cat_node/tail")
gui.set_parent(textnode, tail)
```





## Atlas caveats

The animation data references the images used for the bones by name with the file suffix stripped off. You add images to your Spine project in the Spine software and they are listed in the hierarchy under *Images*:

![Spine images hierarchy](spine_images.png)

This example shows files laid out in a flat structure. It is, however, possible to organize the files in subfolders and the file references will reflect that. For instance, a file *head_parts/eyes.png* on disk will be referenced as *head_parts/eyes* when you use it in a slot. This is also the name stored in the exported Spine data, so when creating the Defold image atlas, all names must match an atlas animation.

If you select <kbd>Add Images</kbd> Defold will automatically create animation groups with the same name as the added files, but with the file suffix stripped off. So, after having added the file *eyes.png* its animation group can be referenced by the name "eyes". This works with file names only, not paths.

So what do you do if your animation references "head_parts/eyes"? The easiest way to accomplish a match is to add an animation group (right click the root node in the Atlas *Outline* view and select *Add Animation Group*). You can then name that group "head_parts/eyes" (it's just a name, not a path and `/` characters are legal) and then add the file "eyes.png" to the group.

![Atlas path names](atlas_names.png)
