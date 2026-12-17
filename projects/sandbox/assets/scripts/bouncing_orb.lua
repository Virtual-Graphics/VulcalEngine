local age = 0.0
local base_x, base_y, base_z = 0, 0, 0

function on_create()
    base_x, base_y, base_z = entity:get_translation()
end

function on_update(dt)
    age = age + dt
    entity:set_translation(base_x, base_y + math.abs(math.sin(age * 4.0)) * 1.6, base_z)
    if age > 6.0 then
        entity:destroy()
    end
end
