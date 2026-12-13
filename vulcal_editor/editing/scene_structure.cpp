#include "vulcal_editor/services/scene_document.h"
#include "vulcal_editor/services/selection.h"

namespace editor {
namespace {
using namespace vulcal::scene;

base::UUID id_of(Entity entity) { return entity.get_component<IDComponent>().id_; }

// ID and name are the only components outside the schema. An unknown EnTT
// pool must not silently disappear when duplicating or undoing a deletion.
void require_known_components(Entity entity, const SceneSchema& schema) {
    const auto& registry = entity.scene().registry();
    std::size_t count = 0;
    for (auto&& [_, pool]: registry.storage()) {
        if (pool.contains(entity.handle())) ++count;
    }
    for (const auto& binding: schema.components()) {
        if (!binding.find_(registry, entity.handle())) continue;
        binding.require_snapshot();
        --count;
    }
    if (count != 2) throw std::logic_error("Entity has unregistered components");
}

struct EntitySnapshot {
    base::UUID id_;
    std::string name_;
    std::vector<std::pair<std::string, ComponentSnapshot::Ptr>> components_;

    EntitySnapshot(Entity entity, const SceneSchema& schema)
        : id_(id_of(entity)), name_(entity.get_component<TagComponent>().name_) {
        const auto& registry = entity.scene().registry();
        for (const auto& binding: schema.components()) {
            if (const auto value = binding.find_(registry, entity.handle())) {
                components_.emplace_back(binding.key_, binding.capture(*value));
            }
        }
    }

    void restore(Scene& scene, const SceneSchema& schema) const {
        if (scene.find_by_id(id_)) throw std::logic_error("Entity UUID already exists");
        auto entity = scene.create_entity(name_);
        try {
            entity.get_component<IDComponent>().id_ = id_;
            for (const auto& [key, snapshot]: components_) {
                if (!schema.find_binding(key)) throw std::logic_error("Missing scene component '" + key + "'");
                snapshot->restore(entity);
            }
        } catch (...) {
            scene.destroy_entity(entity);
            throw;
        }
    }
};

} // namespace

base::UUID SceneDocument::selected_id() const {
    const auto entity = selection_.get(&scene());
    return entity ? id_of(entity) : base::UUID{};
}

void SceneDocument::select_id(base::UUID id) {
    selection_.set(&scene(), id.is_nil() ? Entity{} : scene().find_by_id(id));
}

Entity SceneDocument::record_creation(Entity entity, std::string label) {
    try {
        auto snapshot = std::make_shared<EntitySnapshot>(entity, schema_);
        history_.record_applied(std::move(label), {
            [this, id = snapshot->id_, previous = selected_id()] {
                const auto target = resolve(id);
                require_known_components(target, schema_);
                scene().destroy_entity(target);
                select_id(previous);
                mark_scene_changed();
            },
            [this, snapshot] {
                snapshot->restore(scene(), schema_);
                select_id(snapshot->id_);
                mark_scene_changed();
            }
        });
    } catch (...) {
        scene().destroy_entity(entity);
        throw;
    }
    selection_.set(&scene(), entity);
    mark_scene_changed();
    return entity;
}

Entity SceneDocument::create_entity() {
    prepare_transaction();
    return record_creation(scene().create_entity(), "Create Entity");
}

void SceneDocument::duplicate_entity(Entity source) {
    require_edit_entity(source);
    require_known_components(source, schema_);
    finish_interaction();
    record_creation(scene().duplicate_entity(source, schema_), "Duplicate Entity");
}

void SceneDocument::destroy_entity(Entity entity) {
    require_edit_entity(entity);
    finish_interaction();
    require_known_components(entity, schema_);
    auto snapshot = std::make_shared<EntitySnapshot>(entity, schema_);
    const auto previous = selected_id();
    history_.execute("Delete Entity", {
        [this, snapshot, previous] {
            snapshot->restore(scene(), schema_);
            select_id(previous);
            mark_scene_changed();
        },
        [this, id = snapshot->id_, previous] {
            scene().destroy_entity(resolve(id));
            select_id(previous == id ? base::UUID{} : previous);
            mark_scene_changed();
        }
    });
}

bool SceneDocument::component_occupied(const Binding& binding) const {
    return binding.type_ == typeid(EnvironmentComponent) && !scene().registry().view<const EnvironmentComponent>().empty();
}

void SceneDocument::add_component(Entity entity, const Binding& type) {
    require_edit_entity(entity);
    const auto& binding = registered(type);
    if (binding.required_ || component_occupied(binding)) throw std::logic_error("Cannot add this component");
    binding.require_snapshot();
    finish_interaction();
    auto added = binding.attach_(entity);
    try {
        history_.record_applied("Add " + component_name(binding),
                                component_record(id_of(entity), binding.key_, {}, binding.capture(added)));
    } catch (...) {
        binding.remove_(entity);
        throw;
    }
    mark_scene_changed();
}

void SceneDocument::remove_component(Entity entity, const Binding& type) {
    require_edit_entity(entity);
    const auto& binding = registered(type);
    if (binding.required_) throw std::logic_error("Required entity components cannot be removed");
    const auto value = binding.find_(scene().registry(), entity.handle());
    if (!value) return;
    finish_interaction();
    history_.execute("Remove " + component_name(binding),
                     component_record(id_of(entity), binding.key_, binding.capture(*value), {}));
}

} // namespace editor
