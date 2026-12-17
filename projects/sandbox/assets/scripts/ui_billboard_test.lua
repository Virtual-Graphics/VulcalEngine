local elapsed = 0.0
local sphere = nil
local hud_stats = nil
local billboard_label = nil
local mode_index = 1
local modes = { "spherical", "cylindrical", "none" }

function on_create()
    sphere = scene:find("Sphere")
    hud_stats = scene:find("HUD_Stats")
    billboard_label = scene:find("Billboard_Spherical")
    Log.info("UI & Billboard test script started")
end

function on_update(dt)
    elapsed = elapsed + dt

    if sphere and sphere.valid then
        local x, y, z = sphere:get_translation()
        local speed = 3.0
        if Input.is_key_down(Key.A) or Input.is_key_down(Key.Left) then x = x - speed * dt end
        if Input.is_key_down(Key.D) or Input.is_key_down(Key.Right) then x = x + speed * dt end
        if Input.is_key_down(Key.W) or Input.is_key_down(Key.Up) then z = z - speed * dt end
        if Input.is_key_down(Key.S) or Input.is_key_down(Key.Down) then z = z + speed * dt end
        y = 1.0 + math.sin(elapsed * 2.5) * 0.35
        sphere:set_translation(x, y, z)
    end

    if Input.is_key_pressed(Key.Space) and billboard_label and billboard_label.valid then
        mode_index = (mode_index % #modes) + 1
        billboard_label.world_text.billboard = modes[mode_index]
        billboard_label.world_text.text = "Mode: " .. modes[mode_index]
    end

    if hud_stats and hud_stats.valid then
        local fps = dt > 0.0001 and math.floor(1.0 / dt + 0.5) or 0
        hud_stats.ui_text.text = string.format(
            "FPS: %d  |  Time: %.1fs\nBillboard: %s (Space to switch)",
            fps, elapsed, modes[mode_index]
        )
    end
end
