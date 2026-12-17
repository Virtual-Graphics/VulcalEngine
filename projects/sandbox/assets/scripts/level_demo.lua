local hud_label = nil
local spawn_index = 0

local function refresh_hud()
    if hud_label and hud_label.valid then
        local total = GameState.get("total_spawns", 0)
        local reloads = GameState.get("reloads", 0)
        hud_label.ui_text.text = string.format(
            "Total Spawned (GameState): %d  |  Reloads: %d\nSpace: Spawn Prefab  |  R: Reload  |  M: Menu",
            total, reloads
        )
    end
end

function on_create()
    hud_label = scene:find("Level_HUD")
    refresh_hud()
end

function on_update(dt)
    if Input.is_key_pressed(Key.Space) then
        local roots = scene:spawn_prefab("assets/prefabs/bouncing_orb.vprefab")
        if #roots > 0 then
            spawn_index = spawn_index + 1
            local angle = spawn_index * 0.9
            local radius = 1.8
            roots[1]:set_translation(math.cos(angle) * radius, 0.5, math.sin(angle) * radius)
            GameState.set("total_spawns", GameState.get("total_spawns", 0) + 1)
            refresh_hud()
        end
    elseif Input.is_key_pressed(Key.R) then
        GameState.set("reloads", GameState.get("reloads", 0) + 1)
        scene:reload()
    elseif Input.is_key_pressed(Key.M) then
        scene:load("assets/scenes/menu_demo.vscene")
    end
end
