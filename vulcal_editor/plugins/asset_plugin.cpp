#include "vulcal_editor/plugins/builtin_plugins.h"

#include "asset/asset_manager.h"
#include "asset/gpu_resource_registry.h"
#include "asset_import/importers/material_asset_importer.h"
#include "asset_import/importers/obj_asset_importer.h"
#include "asset_import/importers/texture_asset_importer.h"
#include "base/path_utils.h"
#include "base/string_utils.h"
#include "vulcal_editor/core/editor_registry.h"

#include <IconsLucide.h>

namespace editor {
namespace {

using namespace vulcal::scene;

template<typename Component>
bool selected_with(const EditorContext& ctx) {
    const auto target = ctx.target_entity();
    return ctx.session().has_project() && target && target == ctx.session().selected_entity() && target.has_component<Component>();
}

auto choose_asset(apps::nfd::FileFilter filter) {
    return [filter = std::move(filter)](const EditorContext& ctx, FileParams& p) {
        return p.choose(ctx.interaction().files.open_file(filter, ctx.session().assets_directory()));
    };
}

OperatorResult assign_script(const EditorContext& ctx, const FileParams& p) {
    std::error_code error;
    const auto selected = std::filesystem::canonical(p.path_, error);
    if (error || !base::has_extension(selected, ".lua") || !std::filesystem::is_regular_file(selected))
        throw std::invalid_argument("Select an existing .lua script inside the project directory");
    const auto relative = base::relative_to(selected, ctx.session().project_directory());
    if (relative.empty()) throw std::invalid_argument("The selected script is outside the project directory");
    ctx.document().set_component(ctx.target_entity(), ScriptComponent{ .script_path_ = base::path_to_utf8(relative) });
    return OperatorResult::Finished;
}

} // namespace

void AssetPlugin::register_editor(PluginRegistration& r) {
    using namespace apps::asset_import;
    const auto importer = [this, &r]<typename Component, typename ID>(const char* id, const char* label, apps::nfd::FileFilter filter,
                                                                    ID Component::* member, auto import_file) {
        r.add_operator<FileParams>({ .id_ = id, .label_ = label, .poll_ = selected_with<Component>,
            .execute_ = [this, member, import_file](const EditorContext& ctx, const FileParams& p) {
                // Cooking and cache invalidation are external effects. Only the reference is undoable.
                const auto& session = ctx.session();
                const auto asset = import_file(p.path_, session.project_directory(), session.library_directory());
                gpu_.invalidate(asset);
                assets_.invalidate(asset);
                const auto entity = ctx.target_entity();
                auto value = entity.get_component<Component>();
                value.*member = asset;
                ctx.document().set_component(entity, value);
                return OperatorResult::Finished;
            }, .icon_ = ICON_LC_FOLDER_OPEN, .transaction_ = TransactionPolicy::Scene,
            .prepare_ = choose_asset(std::move(filter)), .ready_ = FileParams::selected });
    };
    importer("asset.import_mesh", "Import mesh", { "Wavefront OBJ", "obj" },
             &MeshRendererComponent::mesh_asset_id_, ObjAssetImporter::import);
    importer("asset.import_material", "Import material", { "Vulcal Material", "vmat" },
             &MeshRendererComponent::material_asset_id_, MaterialAssetImporter::import);
    importer("asset.import_texture", "Import texture", { "Image", "png,jpg,jpeg,bmp,tga" },
             &SpriteRendererComponent::texture_asset_id_, TextureAssetImporter::import);
    importer("asset.import_skybox", "Import skybox", { "Skybox Image", "hdr,exr,png,jpg,jpeg,bmp,tga" },
             &EnvironmentComponent::skybox_texture_, TextureAssetImporter::import);
    r.add_operator<FileParams>({ .id_ = "script.assign", .label_ = "Choose script", .poll_ = selected_with<ScriptComponent>,
        .execute_ = assign_script, .icon_ = ICON_LC_FOLDER_OPEN, .transaction_ = TransactionPolicy::Scene,
        .prepare_ = choose_asset({ "Lua Script", "lua" }), .ready_ = FileParams::selected });
}

} // namespace editor
