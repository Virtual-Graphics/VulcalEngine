local elapsed = 0.0
local env = nil
local orbit_pivot = nil
local bunny = nil
local cam_main = nil
local cam_top = nil
local audio_beacon = nil
local hud_stats = nil
local phys3d_bodies = {}
local phys2d_body = nil

local aa_modes = { "taa", "fxaa", "none" }
local aa_index = 1
local use_top_cam = false
local spawn_counter = 0

function on_create()
    env = scene.environment
    orbit_pivot = scene:find("OrbitPivot")
    bunny = scene:find("StanfordBunny")
    cam_main = scene:find("Camera")
    cam_top = scene:find("Camera_TopDown")
    audio_beacon = scene:find("AudioBeacon")
    hud_stats = scene:find("HUD_Stats")

    local names = { "Phys3D_Sphere", "Phys3D_Capsule", "Phys3D_Cube" }
    for _, n in ipairs(names) do
        local e = scene:find(n)
        if e and e.valid then table.insert(phys3d_bodies, e) end
    end
    phys2d_body = scene:find("Phys2D_Sprite")

    Log.info("[showcase] VulcalEngine Feature Showcase started")
end

function on_update(dt)
    elapsed = elapsed + dt

    -- 1. Hierarchy & Transform animation
    if orbit_pivot and orbit_pivot.valid then
        orbit_pivot:set_rotation(0, elapsed * 1.1, 0)
    end
    if bunny and bunny.valid then
        bunny:set_rotation(0, elapsed * 0.65, 0)
    end

    -- 2. DebugDraw helpers (visible when Debug Lines are enabled in Debug panel)
    Debug.draw_axes(0, 0.05, 0, 1.0, true)
    Debug.draw_box(-4.5, 0.6, 0.0, 2.2, 1.2, 2.2, 0.2, 1.0, 0.4, 1.0, true)

    -- 3. Smooth WASD camera pan for the active camera
    local active_cam = use_top_cam and cam_top or cam_main
    if active_cam and active_cam.valid then
        local cx, cy, cz = active_cam:get_translation()
        local speed = 5.0
        if Input.is_key_down(Key.A) or Input.is_key_down(Key.Left) then cx = cx - speed * dt end
        if Input.is_key_down(Key.D) or Input.is_key_down(Key.Right) then cx = cx + speed * dt end
        if Input.is_key_down(Key.W) or Input.is_key_down(Key.Up) then cz = cz - speed * dt end
        if Input.is_key_down(Key.S) or Input.is_key_down(Key.Down) then cz = cz + speed * dt end
        active_cam:set_translation(cx, cy, cz)
    end

    -- 4. Physics 3D impulse (F)
    if Input.is_key_pressed(Key.F) then
        for i, body in ipairs(phys3d_bodies) do
            if body.valid then
                body:apply_impulse((i - 2) * 0.8, 6.5, 0)
            end
        end
        if audio_beacon and audio_beacon.valid then audio_beacon:play_audio() end
    end

    -- 5. Physics 2D impulse (G)
    if Input.is_key_pressed(Key.G) and phys2d_body and phys2d_body.valid then
        phys2d_body:apply_impulse_2d(0, 6.0)
        if audio_beacon and audio_beacon.valid then audio_beacon:play_audio() end
    end

    -- 6. Play 3D Spatial Audio (P)
    if Input.is_key_pressed(Key.P) and audio_beacon and audio_beacon.valid then
        audio_beacon:play_audio()
    end

    -- 7. Prefab Spawning (Space)
    if Input.is_key_pressed(Key.Space) then
        local roots = scene:spawn_prefab("assets/prefabs/bouncing_orb.vprefab")
        if #roots > 0 then
            spawn_counter = spawn_counter + 1
            local angle = spawn_counter * 1.1
            roots[1]:set_translation(math.cos(angle) * 2.4, 0.7, 1.5 + math.sin(angle) * 1.2)
            GameState.set("total_spawns", GameState.get("total_spawns", 0) + 1)
            if audio_beacon and audio_beacon.valid then audio_beacon:play_audio() end
        end
    end

    -- 8. Post-processing toggles (T = AA, B = Bloom, X = GTAO, C = CAS)
    if env then
        if Input.is_key_pressed(Key.T) then
            aa_index = (aa_index % #aa_modes) + 1
            env.anti_aliasing = aa_modes[aa_index]
        end
        if Input.is_key_pressed(Key.B) then
            env.bloom_enabled = not env.bloom_enabled
        end
        if Input.is_key_pressed(Key.X) then
            env.ao_enabled = not env.ao_enabled
        end
        if Input.is_key_pressed(Key.C) then
            env.cas_enabled = not env.cas_enabled
        end
        if Input.is_key_pressed(Key.K) then
            env.skybox_enabled = not env.skybox_enabled
        end
    end

    -- 9. Switch Camera (E)
    if Input.is_key_pressed(Key.E) and cam_main and cam_top and cam_main.valid and cam_top.valid then
        use_top_cam = not use_top_cam
        cam_main.camera.primary = not use_top_cam
        cam_top.camera.primary = use_top_cam
    end

    -- 10. Multi-scene navigation (R = Reload, M = Menu)
    if Input.is_key_pressed(Key.R) then
        GameState.set("reloads", GameState.get("reloads", 0) + 1)
        scene:reload()
    elseif Input.is_key_pressed(Key.M) then
        scene:load("assets/scenes/menu_demo.vscene")
    end

    -- 11. Live HUD Telemetry
    if hud_stats and hud_stats.valid then
        local fps = dt > 0.0001 and math.floor(1.0 / dt + 0.5) or 0
        local aa_str = env and tostring(env.anti_aliasing) or "n/a"
        local bloom_str = (env and env.bloom_enabled) and "ON" or "OFF"
        local ao_str = (env and env.ao_enabled) and "ON" or "OFF"
        local cas_str = (env and env.cas_enabled) and "ON" or "OFF"
        local cam_str = use_top_cam and "TopDown (Ortho)" or "Main (Persp)"
        hud_stats.ui_text.text = string.format(
            "FPS: %d  |  Time: %.1fs  |  Cam: %s\nAA: %s  |  Bloom: %s  |  GTAO: %s  |  CAS: %s\nPrefabs: %d  |  3D Triggers: %d  |  Reloads: %d",
            fps, elapsed, cam_str,
            aa_str, bloom_str, ao_str, cas_str,
            GameState.get("total_spawns", 0),
            GameState.get("trigger_hits", 0),
            GameState.get("reloads", 0)
        )
    end
end
