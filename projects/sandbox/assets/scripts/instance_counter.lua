local updates = 0
local elapsed = 0

function on_create()
    Log.info("[script][instance_counter] Independent script instance started for " .. entity.name)
end

function on_update(dt)
    updates = updates + 1
    elapsed = elapsed + dt

    if updates % 120 == 0 then
        Log.info(string.format("[script][instance_counter] %s: %d updates, %.1f seconds", entity.name, updates, elapsed))
    end
end

function on_destroy()
    Log.info(string.format("[script][instance_counter] %s finished after %d updates", entity.name, updates))
end
