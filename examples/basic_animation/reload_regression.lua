-- Automation-only checks for the two models and GUI nodes in Basic Animation.
local M = {}
local scene = "/assets/spineboy/spineboy.spinescenec"

-- Spine queues every track before delivering the first footstep. Reload in
-- that callback, then replace one of the tracks with the very same animation.
local function test_pending_events(target, is_gui, done)
	local play = is_gui and gui.play_spine_anim or spine.play_anim
	local once = is_gui and gui.PLAYBACK_ONCE_FORWARD or go.PLAYBACK_ONCE_FORWARD
	local cancel = is_gui and gui.cancel_spine or spine.cancel
	local received = {}
	local function unexpected()
		error("Delivered a queued notification to a replaced or cancelled track")
	end
	cancel(target)
	play(target, "walk", once, { playback_rate = 0 }, function()
		if #received > 0 then
			table.insert(received, "seek")
			return
		end
		table.insert(received, "reload")
		resource.set(scene, resource.load(scene))
		play(target, "shoot", once, { track = 4, playback_rate = 0 }, unexpected)
		cancel(target, { track = 5 })
		timer.delay(0, false, function()
			local order = table.concat(received, ",")
			assert(order == "reload,done,footstep", "Unexpected reload notifications: " .. order)
			-- Seek across the second footstep and reload twice before
			-- the next update. Neither reload may consume the event.
			if is_gui then
				gui.set_spine_cursor(target, 0.75)
			else
				go.set(target, "cursor", 0.75)
			end
			resource.set(scene, resource.load(scene))
			resource.set(scene, resource.load(scene))
			assert(#received == 3, "Reload dispatched a pending seek synchronously")
			timer.delay(0, false, function()
				assert(table.concat(received, ",") == order .. ",seek", "Lost or repeated the seek footstep")
				cancel(target)
				done()
			end)
		end)
	end)
	play(target, "shoot", once, { track = 2, offset = 1, playback_rate = 0 }, function(self, id, gui_id)
		assert((is_gui and gui_id or id) == hash("spine_animation_done"))
		table.insert(received, "done")
		-- Track 3 still has a footstep in the original queue.
		resource.set(scene, resource.load(scene))
	end)
	play(target, "walk", once, { track = 3, playback_rate = 0 }, function(self, id, gui_id)
		assert((is_gui and gui_id or id) == hash("spine_event"))
		table.insert(received, "footstep")
	end)
	for track = 4, 5 do
		play(target, "shoot", once, { track = track, offset = 1, playback_rate = 0 }, unexpected)
	end
end

-- A completed track can hold its final pose indefinitely. Reloading from its
-- completion must not transfer the spent Lua closure to that restored track.
local function test_completion_reload(target, is_gui, done)
	local weak = setmetatable({}, { __mode = "v" })
	local function callback(self, id_or_node, message_or_id)
		local id = is_gui and message_or_id or id_or_node
		if id ~= hash("spine_animation_done") then return end
		resource.set(scene, resource.load(scene))
		timer.delay(0, false, function()
			local animation = is_gui and gui.get_spine_animation(target) or go.get(target, "animation")
			assert(animation == hash("shoot"), "Reload dropped the completed animation")
			collectgarbage("collect")
			assert(not weak[1], "Reload retained a completed one-shot callback")
			done()
		end)
	end
	weak[1] = callback
	local options = { offset = 1, playback_rate = 0 }
	if is_gui then
		gui.play_spine_anim(target, "shoot", gui.PLAYBACK_ONCE_FORWARD, options, callback)
	else
		spine.play_anim(target, "shoot", go.PLAYBACK_ONCE_FORWARD, options, callback)
	end
end

-- Squirrel has no walk track. Collect while the dropped callback is still
-- running, then restore Spineboy and check that another callback can run.
local function drop_walk()
	local original = resource.load(scene)
	resource.set(scene, resource.load("/assets/squirrel/squirrel.spinescenec"))
	collectgarbage("collect")
	resource.set(scene, original)
end

local function test_callback_reload(url)
	spine.play_anim(url, "walk", go.PLAYBACK_ONCE_FORWARD, {}, function(self, id)
		if id ~= hash("spine_event") then return end
		drop_walk()
		assert(go.get(url, "animation") ~= hash("walk"))
		msg.post("/gui#gui", "test_callback_reload")
	end)
end

local function test_first_events(url)
	local steps, completions = 0, 0
	local original = resource.load(scene)
	spine.cancel(url)
	-- Walk starts with a footstep. Pausing at time zero makes any replay visible.
	spine.play_anim(url, "walk", go.PLAYBACK_LOOP_FORWARD, { playback_rate = 0 }, function(self, id, message)
		if id == hash("spine_event") and message.event_id == hash("footstep") then
			steps = steps + 1
		end
	end)
	resource.set(scene, original)
	assert(steps == 0, "Reload dispatched a footstep synchronously")
	timer.delay(0, false, function()
		assert(steps == 1, "Reload lost the initial walk footstep")
		-- Reload with one applied track and one new one-shot starting at its end.
		local options = { track = 2, offset = 1, playback_rate = 0 }
		spine.play_anim(url, "shoot", go.PLAYBACK_ONCE_FORWARD, options, function(self, id)
			if id == hash("spine_animation_done") then completions = completions + 1 end
		end)
		resource.set(scene, original)
		assert(completions == 0, "Reload dispatched completion synchronously")
		timer.delay(0, false, function()
			assert(completions == 1, "Reload lost the new track's completion")
			assert(steps == 1, "Reload repeated an already delivered footstep")
			print("Model first events after reload passed")
			test_pending_events(url, false, function()
				test_completion_reload(url, false, function() test_callback_reload(url) end)
			end)
		end)
	end)
end

-- Reload from the last model to finish. The other model has already updated
-- and must keep its IK pose until the next late update.
local function test_live_ik_pose(url, done)
	local models = { url, "#spinemodel1" }
	local completed = 0
	local function on_done(self, id)
		if id ~= hash("spine_animation_done") then return end
		completed = completed + 1
		if completed < #models then return end
		local before = {}
		for i, model in ipairs(models) do
			before[i] = go.get_position(spine.get_go(model, "crosshair"))
		end
		resource.set(scene, resource.load(scene))
		-- Post-update creates the new bone objects from the restored pose.
		timer.delay(0, false, function()
			for i, model in ipairs(models) do
				local after = go.get_position(spine.get_go(model, "crosshair"))
				assert(vmath.length(after - before[i]) < 0.001, "IK target jumped on reload for " .. model)
				spine.reset_ik_target(model, "aim-ik")
			end
			print("Model IK pose restored during reload passed")
			done()
		end)
	end
	for _, model in ipairs(models) do
		spine.cancel(model)
		spine.play_anim(model, "aim", go.PLAYBACK_LOOP_FORWARD, { playback_rate = 0 })
		-- The last model's callback runs before its bone objects update.
		-- Follow a stationary game object so mouse input cannot change the expected pose.
		spine.set_ik_target(model, "aim-ik", "label")
	end
	timer.delay(0, false, function()
		for _, model in ipairs(models) do
			spine.play_anim(model, "shoot", go.PLAYBACK_ONCE_FORWARD, { track = 2, offset = 1, playback_rate = 0 }, on_done)
		end
	end)
end

local function test_ik_reload(url, shared_reload, done)
	local other = "#spinemodel1"
	local bone = spine.get_go(other, "gun-tip")
	spine.set_ik_target(url, "aim-ik", bone)
	if shared_reload then
		-- An ordinary target must survive the shared scene reload.
		spine.set_ik_target(other, "aim-ik", "ik-target")
		resource.set(scene, resource.load(scene))
	else
		-- Rebuild just the bone owner, without notifying the follower.
		go.set(other, "spine_scene", go.get(other, "spine_scene"))
	end

	-- Wait for deletion and one update of the following model.
	timer.delay(0, true, function(self, handle)
		if go.exists(bone) then return end
		timer.cancel(handle)
		timer.delay(0, false, function()
			assert(not pcall(spine.reset_ik_target, url, "aim-ik"), "IK still follows a deleted bone")
			if shared_reload then spine.reset_ik_target(other, "aim-ik") end
			done()
		end)
	end)
end

-- Removing an obsolete target must not change which object the constraint follows.
local function test_ik_retarget(url, done)
	local other = "#spinemodel1"
	local bone = spine.get_go(other, "gun-tip")
	spine.cancel(url)
	spine.play_anim(url, "aim", go.PLAYBACK_LOOP_FORWARD, { playback_rate = 0 })
	spine.set_ik_target(url, "aim-ik", bone)
	spine.set_ik_target(url, "aim-ik", "go")
	spine.set_ik_target(url, "aim-ik", "label")
	timer.delay(0, false, function()
		local crosshair = spine.get_go(url, "crosshair")
		local before = go.get_position(crosshair)
		go.set(other, "spine_scene", go.get(other, "spine_scene"))
		timer.delay(0, true, function(self, handle)
			if go.exists(bone) then return end
			timer.cancel(handle)
			timer.delay(0, false, function()
				assert(vmath.length(go.get_position(crosshair) - before) < 0.001, "Obsolete IK target replaced the latest target")
				spine.reset_ik_target(url, "aim-ik")
				assert(not pcall(spine.reset_ik_target, url, "aim-ik"), "One reset left a duplicate IK binding")
				done()
			end)
		end)
	end)
end

function M.test_model(url)
	spine.reset_ik_target(url, "aim-ik")
	test_ik_reload(url, true, function()
		test_ik_reload(url, false, function()
			test_ik_retarget(url, function()
				print("Cross-model IK reload passed")
				test_live_ik_pose(url, function() test_first_events(url) end)
			end)
		end)
	end)
end

-- Hold the hip away from setup pose, then reload during the next track's
-- completion. Read the bone immediately, before the next GUI update can fix it.
local function test_gui_pose(node, pending, done)
	gui.cancel_spine(node)
	local hip = gui.get_spine_bone(node, "hip")
	local steps = 0
	local function reload()
		local before = gui.get_position(hip)
		local pending_steps = 0
		gui.play_spine_anim(node, "walk", gui.PLAYBACK_ONCE_FORWARD, pending, function()
			pending_steps = pending_steps + 1
			timer.delay(0, false, function()
				assert(steps == 1 and pending_steps == 1, "Reload repeated a GUI footstep")
				gui.cancel_spine(node)
				done(node)
			end)
		end)
		resource.set(scene, resource.load(scene))
		assert(vmath.length(gui.get_position(hip) - before) < 0.001, "GUI bone jumped to setup pose on reload")
		assert(pending_steps == 0, "Restoring the GUI pose dispatched a new track's event")
	end
	gui.play_spine_anim(node, "walk", gui.PLAYBACK_ONCE_FORWARD, { playback_rate = 0 }, function()
		steps = steps + 1
		timer.delay(0, false, function()
			gui.play_spine_anim(node, "shoot", gui.PLAYBACK_ONCE_FORWARD, { track = 2, offset = 1, playback_rate = 0 }, reload)
		end)
	end)
end

local function test_gui_callback(node)
	gui.play_spine_anim(node, "walk", gui.PLAYBACK_ONCE_FORWARD, {}, function(self, node, id)
		if id ~= hash("spine_event") then return end
		drop_walk()
		assert(gui.get_spine_animation(node) ~= hash("walk"))
		gui.play_spine_anim(node, "idle", gui.PLAYBACK_ONCE_FORWARD, { playback_rate = 100 }, function(self, node, id)
			if id == hash("spine_animation_done") then
				print("GO and GUI callback reload passed")
			end
		end)
	end)
end

function M.test_gui(node)
	test_pending_events(node, true, function()
		print("GO and GUI pending reload events passed")
		test_completion_reload(node, true, function()
			print("GO and GUI completion cleanup passed")
			test_gui_pose(node, { track = 3, playback_rate = 0 }, function()
				-- Starting a fade on the same track must keep the outgoing
				-- walk pose until the incoming walk gets its first update.
				test_gui_pose(node, { track = 1, playback_rate = 0, blend_duration = 0.25 }, function()
					print("GUI pose restored during reload passed")
					test_gui_callback(node)
				end)
			end)
		end)
	end)
end

return M
