local stats_label = nil

function on_create()
    stats_label = scene:find("Menu_Stats")
    local visits = GameState.get("menu_visits", 0) + 1
    GameState.set("menu_visits", visits)
    if stats_label and stats_label.valid then
        local spawns = GameState.get("total_spawns", 0)
        stats_label.ui_text.text = string.format("Visits: %d  |  Total Prefabs Spawned: %d", visits, spawns)
    end
end

function on_update(dt)
    if Input.is_key_pressed(Key.Enter) or Input.is_key_pressed(Key.Space) then
        scene:load("assets/scenes/level_demo.vscene")
    end
end
