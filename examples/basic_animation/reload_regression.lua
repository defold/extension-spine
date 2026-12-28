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

function M.test_model(url)
	test_first_events(url)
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
