#include "script/script_runtime.h"

#include "base/profiler.h"

#include "base/logger.h"
#include "base/path_utils.h"
#include "base/string_utils.h"
#include "physics/physics2d/physics_system_2d.h"
#include "physics/physics3d/physics_system_3d.h"
#include "resource/directory_provider.h"
#include "resource/resource_provider.h"
#include "scene/components.h"
#include "script/lua/lua_script_backend.h"

#include <stdexcept>

namespace vulcal::script {
namespace {

std::string extension_key(std::string_view extension) {
    auto key = base::to_lower(extension);
    if (!key.empty() && key.front() != '.') key.insert(key.begin(), '.');
    return key;
}

} // namespace

ScriptRuntime::ScriptRuntime(const scene::SceneSchema& schema) : schema_(schema) {
    register_backend(std::make_unique<lua::LuaScriptBackend>());
}

ScriptRuntime::~ScriptRuntime() {
    set_physics_system_2d(nullptr);
    set_physics_system_3d(nullptr);
    stop();
}

void ScriptRuntime::set_services(RuntimeServices services) {
    auto* next_p2d = services.physics2d;
    auto* next_p3d = services.physics3d;
    services.physics2d = services_.physics2d;
    services.physics3d = services_.physics3d;
    services_ = std::move(services);
    set_physics_system_2d(next_p2d);
    set_physics_system_3d(next_p3d);
}

void ScriptRuntime::set_physics_system_2d(physics::PhysicsSystem2D* physics2d) {
    if (services_.physics2d == physics2d) return;
    if (services_.physics2d) {
        services_.physics2d->set_callbacks({});
    }
    services_.physics2d = physics2d;
    if (services_.physics2d) {
        services_.physics2d->set_callbacks({
            .on_collision_enter = [this](scene::Entity a, scene::Entity b) { dispatch_collision_enter(a, b); },
            .on_collision_exit  = [this](scene::Entity a, scene::Entity b) { dispatch_collision_exit(a, b); },
            .on_trigger_enter   = [this](scene::Entity a, scene::Entity b) { dispatch_trigger_enter(a, b); },
            .on_trigger_exit    = [this](scene::Entity a, scene::Entity b) { dispatch_trigger_exit(a, b); },
        });
    }
}

void ScriptRuntime::set_physics_system_3d(physics::PhysicsSystem3D* physics3d) {
    if (services_.physics3d == physics3d) return;
    if (services_.physics3d) {
        services_.physics3d->set_callbacks({});
    }
    services_.physics3d = physics3d;
    if (services_.physics3d) {
        services_.physics3d->set_callbacks({
            .on_collision_enter = [this](scene::Entity a, scene::Entity b) { dispatch_collision_enter(a, b); },
            .on_collision_exit  = [this](scene::Entity a, scene::Entity b) { dispatch_collision_exit(a, b); },
            .on_trigger_enter   = [this](scene::Entity a, scene::Entity b) { dispatch_trigger_enter(a, b); },
            .on_trigger_exit    = [this](scene::Entity a, scene::Entity b) { dispatch_trigger_exit(a, b); },
        });
    }
}

void ScriptRuntime::register_backend(std::unique_ptr<ScriptBackend> backend) {
    if (!backend) throw std::invalid_argument("Script backend cannot be null");
    auto extension = extension_key(backend->extension());
    if (extension.empty() || extension == ".") throw std::invalid_argument("Backend extension is empty");
    backends_.insert_or_assign(std::move(extension), std::move(backend));
}

void ScriptRuntime::start(scene::Scene& scene, const std::filesystem::path& project_root) {
    std::error_code ec;
    if (!project_root.empty() && std::filesystem::is_directory(project_root, ec) && !ec) {
        start(scene, std::make_shared<resource::DirectoryProvider>(project_root));
        return;
    }
    stop();
    scene_ = &scene;
}

void ScriptRuntime::start(scene::Scene& scene, std::shared_ptr<const resource::ResourceProvider> resources) {
    stop();
    owned_resources_ = std::move(resources);
    if (owned_resources_) {
        scene_               = &scene;
        resources_           = owned_resources_.get();
        services_.resources  = resources_;
        sync_new_scripts();
    } else {
        scene_ = &scene;
    }
}

void ScriptRuntime::start(scene::Scene& scene, const resource::ResourceProvider& resources) {
    VULCAL_PROFILE_SCOPE();
    stop();
    scene_              = &scene;
    resources_          = &resources;
    services_.resources = resources_;
    sync_new_scripts();
}

void ScriptRuntime::attach_script(scene::Entity entity, const scene::ScriptComponent& component) {
    if (!scene_ || !resources_) return;
    attached_entities_.insert(entity.handle());

    const auto entity_id      = entity.get_component<scene::IDComponent>().id_.to_string();
    const auto requested_path = component.script_path_;
    try {
        const auto logical_path = base::path_from_utf8(requested_path);
        if (requested_path.empty() || logical_path.is_absolute() || logical_path.has_root_name() || logical_path.has_root_directory() ||
            requested_path.find('\\') != std::string::npos || requested_path.find(':') != std::string::npos) {
            throw std::runtime_error("Script path must be project-relative");
        }
        const auto backend = backends_.find(extension_key(logical_path.extension().string()));
        if (backend == backends_.end()) {
            throw std::runtime_error("No backend for script extension");
        }

        if (!resources_->contains(requested_path)) throw std::runtime_error("Script file does not exist");
        const auto source = resources_->read_text(requested_path);

        VULCAL_PROFILE_SCOPE_NAMED("Script create");
        VULCAL_PROFILE_TEXT(requested_path.data(), requested_path.size());
        RuntimeServices ctx_services = services_;
        ctx_services.resources       = resources_;
        auto instance = backend->second->create_source(ScriptContext{ *scene_, entity, schema_, std::move(ctx_services) }, source, requested_path);
        if (!instance) {
            throw std::runtime_error("Backend returned an empty script instance");
        }

        entries_.push_back(Entry{ entity, std::move(instance), entity_id, requested_path, true });
        try {
            entries_.back().instance->on_create();
        } catch (const std::exception& error) {
            entries_.back().active = false;
            base::log::error("[script] Script on_create failed for entity {} at '{}': {}", entity_id, requested_path, error.what());
        } catch (...) {
            entries_.back().active = false;
            base::log::error("[script] Script on_create failed for entity {} at '{}'", entity_id, requested_path);
        }
    } catch (const std::exception& error) {
        base::log::error("[script] Could not start script for entity {} at '{}': {}", entity_id, requested_path, error.what());
    } catch (...) {
        base::log::error("[script] Could not start script for entity {} at '{}'", entity_id, requested_path);
    }
}

void ScriptRuntime::sync_new_scripts() {
    if (!scene_ || !resources_) return;
    std::vector<std::pair<scene::Entity, scene::ScriptComponent>> pending;
    scene_->each<scene::ScriptComponent>([&](scene::Entity entity, scene::ScriptComponent& component) {
        if (!attached_entities_.contains(entity.handle())) {
            pending.emplace_back(entity, component);
        }
    });
    for (const auto& [entity, component] : pending) {
        if (entity.valid() && entity.has_component<scene::ScriptComponent>()) {
            attach_script(entity, component);
        }
    }
}

void ScriptRuntime::update(float delta_time) {
    VULCAL_PROFILE_SCOPE();
    // 1. Clean up scripts whose entities were destroyed or lost ScriptComponent.
    auto entry = entries_.begin();
    while (entry != entries_.end()) {
        if (!entry->entity.valid() || !entry->entity.has_component<scene::ScriptComponent>()) {
            attached_entities_.erase(entry->entity.handle());
            try {
                entry->instance->on_destroy();
            } catch (const std::exception& error) {
                base::log::error("[script] Script on_destroy failed for entity {} at '{}': {}", entry->entity_id, entry->script_path, error.what());
            } catch (...) {
                base::log::error("[script] Script on_destroy failed for entity {} at '{}'", entry->entity_id, entry->script_path);
            }
            entry = entries_.erase(entry);
            continue;
        }
        ++entry;
    }

    // 2. Attach scripts for any newly created entities (e.g. from spawn_prefab).
    sync_new_scripts();

    // 3. Update active entries by index (safe if a script spawns another entity during on_update).
    VULCAL_PROFILE_PLOT("Script/Instances", entries_.size());
    const std::size_t count = entries_.size();
    for (std::size_t i = 0; i < count && i < entries_.size(); ++i) {
        auto& current = entries_[i];
        if (!current.active || !current.entity.valid() || !current.entity.has_component<scene::ScriptComponent>()) {
            continue;
        }
        try {
            VULCAL_PROFILE_SCOPE_NAMED("Script on_update");
            VULCAL_PROFILE_TEXT(current.script_path.data(), current.script_path.size());
            current.instance->on_update(delta_time);
        } catch (const std::exception& error) {
            current.active = false;
            base::log::error("[script] Script on_update failed for entity {} at '{}': {}", current.entity_id, current.script_path, error.what());
        } catch (...) {
            current.active = false;
            base::log::error("[script] Script on_update failed for entity {} at '{}'", current.entity_id, current.script_path);
        }
    }
}

void ScriptRuntime::stop() {
    VULCAL_PROFILE_SCOPE();
    for (auto& entry: entries_) {
        try {
            entry.instance->on_destroy();
        } catch (const std::exception& error) {
            base::log::error("[script] Script on_destroy failed for entity {} at '{}': {}", entry.entity_id, entry.script_path, error.what());
        } catch (...) {
            base::log::error("[script] Script on_destroy failed for entity {} at '{}'", entry.entity_id, entry.script_path);
        }
    }
    entries_.clear();
    attached_entities_.clear();
    scene_              = nullptr;
    resources_          = nullptr;
    services_.resources = nullptr;
    owned_resources_.reset();
}

void ScriptRuntime::dispatch_collision_enter(scene::Entity a, scene::Entity b) {
    if (!scene_) return;
    for (auto& entry: entries_) {
        if (!entry.active || !entry.entity.valid()) continue;
        scene::Entity other;
        if (entry.entity == a) other = b;
        else if (entry.entity == b) other = a;
        else continue;
        if (!other.valid()) continue;
        try {
            entry.instance->on_collision_enter(other);
        } catch (const std::exception& error) {
            entry.active = false;
            base::log::error("[script] Script on_collision_enter failed for entity {} at '{}': {}", entry.entity_id, entry.script_path, error.what());
        } catch (...) {
            entry.active = false;
            base::log::error("[script] Script on_collision_enter failed for entity {} at '{}'", entry.entity_id, entry.script_path);
        }
    }
}

void ScriptRuntime::dispatch_collision_exit(scene::Entity a, scene::Entity b) {
    if (!scene_) return;
    for (auto& entry: entries_) {
        if (!entry.active || !entry.entity.valid()) continue;
        scene::Entity other;
        if (entry.entity == a) other = b;
        else if (entry.entity == b) other = a;
        else continue;
        if (!other.valid()) continue;
        try {
            entry.instance->on_collision_exit(other);
        } catch (const std::exception& error) {
            entry.active = false;
            base::log::error("[script] Script on_collision_exit failed for entity {} at '{}': {}", entry.entity_id, entry.script_path, error.what());
        } catch (...) {
            entry.active = false;
            base::log::error("[script] Script on_collision_exit failed for entity {} at '{}'", entry.entity_id, entry.script_path);
        }
    }
}

void ScriptRuntime::dispatch_trigger_enter(scene::Entity a, scene::Entity b) {
    if (!scene_) return;
    for (auto& entry: entries_) {
        if (!entry.active || !entry.entity.valid()) continue;
        scene::Entity other;
        if (entry.entity == a) other = b;
        else if (entry.entity == b) other = a;
        else continue;
        if (!other.valid()) continue;
        try {
            entry.instance->on_trigger_enter(other);
        } catch (const std::exception& error) {
            entry.active = false;
            base::log::error("[script] Script on_trigger_enter failed for entity {} at '{}': {}", entry.entity_id, entry.script_path, error.what());
        } catch (...) {
            entry.active = false;
            base::log::error("[script] Script on_trigger_enter failed for entity {} at '{}'", entry.entity_id, entry.script_path);
        }
    }
}

void ScriptRuntime::dispatch_trigger_exit(scene::Entity a, scene::Entity b) {
    if (!scene_) return;
    for (auto& entry: entries_) {
        if (!entry.active || !entry.entity.valid()) continue;
        scene::Entity other;
        if (entry.entity == a) other = b;
        else if (entry.entity == b) other = a;
        else continue;
        if (!other.valid()) continue;
        try {
            entry.instance->on_trigger_exit(other);
        } catch (const std::exception& error) {
            entry.active = false;
            base::log::error("[script] Script on_trigger_exit failed for entity {} at '{}': {}", entry.entity_id, entry.script_path, error.what());
        } catch (...) {
            entry.active = false;
            base::log::error("[script] Script on_trigger_exit failed for entity {} at '{}'", entry.entity_id, entry.script_path);
        }
    }
}

} // namespace vulcal::script
