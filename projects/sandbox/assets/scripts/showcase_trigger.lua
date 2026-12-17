function on_trigger_enter(other)
    local hits = GameState.get("trigger_hits", 0) + 1
    GameState.set("trigger_hits", hits)
    local beacon = scene:find("AudioBeacon")
    if beacon and beacon.valid then
        beacon:play_audio()
    end
end
