local failed = false

function on_create()
    Log.warn("[script][fail_once] Failure isolation demo attached to " .. entity.name)
end

function on_update(dt)
    if not failed then
        failed = true
        error("Intentional test error: this instance should stop updating")
    end
end

function on_destroy()
    Log.info("[script][fail_once] Failure isolation demo destroyed for " .. entity.name)
end
