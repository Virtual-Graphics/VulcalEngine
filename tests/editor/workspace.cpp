#include "vulcal_editor/settings/settings_storage.h"
#include "vulcal_editor/workspace/workspace_storage.h"
#include "base/uuid.h"

#include <gtest/gtest.h>

namespace {
using namespace editor;

struct WorkspaceFiles : testing::Test {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / ("ve-workspace-" + base::UUID::generate().to_string());
    WorkspaceStorage files{ root };
    void TearDown() override { std::filesystem::remove_all(root); }
};

TEST(WorkspaceAutoSave, DebouncesEditsBoundsWaitAndBacksOffAfterFailure) {
    settings::AutoSave save;
    EXPECT_FALSE(save.due(60));
    save.mark_dirty();
    EXPECT_FALSE(save.due(1));
    save.mark_dirty();
    EXPECT_FALSE(save.due(1));
    EXPECT_TRUE(save.due(1));
    save.failed();
    EXPECT_TRUE(save.dirty());
    EXPECT_FALSE(save.due(9));
    EXPECT_TRUE(save.due(1));
    save.saved();
    for (int i = 0; i < 30; ++i) {
        save.mark_dirty();
        EXPECT_EQ(save.due(1), i == 29);
    }
}

TEST_F(WorkspaceFiles, RoundTripsOrderVisibilityLayoutAndUnknownPlugins) {
    WorkspaceCatalog catalog;
    catalog.entries_.push_back({ "42", "Debug" });
    catalog.projects_["project.vproj"] = catalog.active_ = "42";
    files.save_catalog(catalog);
    auto restored = files.catalog();
    EXPECT_EQ(restored.entries_.at(1).name_, "Debug");
    EXPECT_EQ(restored.active_, "42");
    EXPECT_EQ(restored.projects_.at("project.vproj"), "42");
    WorkspaceSnapshot snapshot;
    snapshot.layout_ = "[Window][window.viewport]\nSize=100,1024\n";
    snapshot.visibility_["inspector"] = false;
    snapshot.plugins_["missing"]["data"]["x"] = 5;
    files.save("42", snapshot);
    auto data = files.load("42");
    EXPECT_EQ(data.layout_, snapshot.layout_);
    EXPECT_FALSE(data.visibility_.at("inspector"));
    EXPECT_EQ(data.plugins_.at("missing")["data"]["x"].as<int>(), 5);
    files.save("42", {});
    EXPECT_TRUE(files.load("42").plugins_.empty());
}

TEST_F(WorkspaceFiles, RejectsInvalidPathsAndDamagedLayoutsAndCleansUpFailedWrites) {
    EXPECT_THROW(files.save("../invalid", {}), std::runtime_error);
    files.save("layout", {});
    const auto path = root / "workspaces/layout.yaml";
    auto doc = YAML::Load(settings::read(path));
    doc["layout"]["data"] = "incomplete";
    settings::write_atomic(path, YAML::Dump(doc));
    EXPECT_THROW(files.load("layout"), std::runtime_error);
    EXPECT_THROW(settings::write_atomic(root / "workspaces", "bad"), std::runtime_error);
    EXPECT_TRUE(std::filesystem::exists(path));
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(root), {}), 1);
}

} // namespace
