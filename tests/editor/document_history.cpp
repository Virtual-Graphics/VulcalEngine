#include "vulcal_editor/core/editor_session.h"
#include "vulcal_editor/project/project_session.h"
#include "asset/asset_manager.h"

#include <gtest/gtest.h>

namespace {
using namespace vulcal::scene;

struct DocumentHistory : testing::Test {
    editor::EditorSession session;
    editor::SceneDocument& doc = session.document();
    Scene& scene() { return session.scene(); }
    void SetUp() override { doc.set_scene(std::make_unique<Scene>()); }
};

TEST(DocumentHistoryIsolation, SessionsHaveIndependentLimitsAndDoNotAcceptForeignTypes) {
    editor::EditorSession first{ 1 }, second;
    first.document().new_scene();
    second.document().new_scene();
    const auto entity = first.document().create_entity();
    first.document().set_component(entity, TagComponent{ "Updated" });
    ASSERT_TRUE(first.document().undo());
    EXPECT_FALSE(first.document().can_undo());
    EXPECT_TRUE(first.document().scene_dirty());
    EXPECT_FALSE(second.document().can_undo());
    EXPECT_FALSE(second.document().scene_dirty());
    struct First { int x_; };
    struct Second { int x_; };
    first.schema().component<First>("first", "same_key");
    second.schema().component<Second>("second", "same_key");
    EXPECT_THROW(first.document().add_component(entity, second.schema().binding(typeid(Second))), std::invalid_argument);
    EXPECT_FALSE(entity.has_component<Second>());
    EXPECT_TRUE(first.document().can_redo());
}

TEST_F(DocumentHistory, FailedCustomRestoreCancelsPreviewAndLeavesNoPartialEntity) {
    struct Counter { int value_ = 0; };
    struct Policy {
        static int capture(const Counter& value) { return value.value_; }
        static Counter restore(int state) {
            if (state < 0) throw std::runtime_error("Invalid counter");
            return Counter{ state };
        }
    };
    session.schema().component<Counter, Policy>("test.counter", "counter");
    const auto entity = scene().create_entity();
    entity.add_component<Counter>();
    doc.set_component(entity, Counter{ 5 }, { "counter", true });
    EXPECT_THROW(doc.set_component(entity, Counter{ -1 }, { "counter", true }), std::runtime_error);
    EXPECT_EQ(entity.get_component<Counter>().value_, 0);
    EXPECT_FALSE(doc.interacting());
    EXPECT_FALSE(doc.scene_dirty());
    entity.get_component<Counter>().value_ = -1;
    doc.destroy_entity(entity);
    EXPECT_THROW(doc.undo(), std::runtime_error);
    EXPECT_TRUE(scene().registry().view<IDComponent>().empty());
    EXPECT_TRUE(doc.can_undo());
    EXPECT_FALSE(doc.can_redo());
}

TEST_F(DocumentHistory, CaptureOrDrawerFailureCancelsOnlyItsOwnPreview) {
    struct Counter { int value_ = 0; };
    struct Policy {
        static int capture(const Counter& value) {
            if (value.value_ < 0) throw std::runtime_error("Invalid counter");
            return value.value_;
        }
        static Counter restore(int value) { return { value }; }
    };
    session.schema().component<Counter, Policy>("test.counter", "counter");
    const auto entity = scene().create_entity();
    entity.add_component<Counter>();
    const editor::EditInteraction gesture{ .source_ = "value", .active_ = true, .owner_ = "counter" };
    doc.set_component(entity, Counter{ 1 }, gesture);
    EXPECT_THROW(doc.set_component(entity, Counter{ -1 }, { .source_ = "value", .active_ = true, .owner_ = "other" }),
                 std::runtime_error);
    EXPECT_TRUE(doc.interacting());
    EXPECT_EQ(entity.get_component<Counter>().value_, 1);
    EXPECT_THROW(doc.set_component(entity, Counter{ -1 }, gesture), std::runtime_error);
    EXPECT_FALSE(doc.interacting());
    EXPECT_EQ(entity.get_component<Counter>().value_, 0);
    doc.set_component(entity, Counter{ 2 }, gesture);
    EXPECT_THROW(doc.edit_component(entity, session.schema().binding(typeid(Counter)), [](auto) -> bool {
        throw std::runtime_error("Drawer failed");
    }, gesture), std::runtime_error);
    doc.end_edit_frame();
    EXPECT_FALSE(doc.interacting());
    EXPECT_EQ(entity.get_component<Counter>().value_, 0);
    EXPECT_FALSE(doc.can_undo());
    EXPECT_FALSE(doc.scene_dirty());
}

TEST_F(DocumentHistory, StructuralReplayRestoresIdentitySelectionAndIndependentData) {
    const auto first = doc.create_entity();
    const auto first_id = first.get_component<IDComponent>().id_;
    doc.set_component(first, TagComponent{ "Source" });
    doc.add_component<CameraComponent>(first);
    doc.duplicate_entity(first);
    const auto copy = session.selected_entity();
    const auto id = copy.get_component<IDComponent>().id_;
    EXPECT_FALSE(copy.get_component<CameraComponent>().primary_);
    doc.destroy_entity(copy);
    EXPECT_FALSE(session.selected_entity());
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(session.selected_entity(), scene().find_by_id(id));
    EXPECT_NE(session.selected_entity(), copy);
    ASSERT_TRUE(doc.undo());
    EXPECT_FALSE(scene().find_by_id(id));
    EXPECT_EQ(session.selected_entity(), first);
    ASSERT_TRUE(doc.undo());
    EXPECT_FALSE(first.has_component<CameraComponent>());
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(first.get_component<TagComponent>().name_, "Entity");
    ASSERT_TRUE(doc.undo());
    EXPECT_FALSE(doc.scene_dirty());
    EXPECT_FALSE(session.selected_entity());
    for (int i = 0; i < 4; ++i) ASSERT_TRUE(doc.redo());
    ASSERT_TRUE(scene().find_by_id(first_id));
    const auto restored = scene().find_by_id(id);
    ASSERT_TRUE(restored);
    EXPECT_EQ(restored, session.selected_entity());
    EXPECT_EQ(restored.get_component<TagComponent>().name_, "Source Copy");
    EXPECT_FALSE(restored.get_component<CameraComponent>().primary_);
    ASSERT_TRUE(doc.redo());
    EXPECT_FALSE(scene().find_by_id(id));
    EXPECT_FALSE(session.selected_entity());
}

TEST_F(DocumentHistory, CustomComponentsKeepUnreflectedDataAcrossSchemaGrowthAndRecreation) {
    struct Stats { int points_; std::string note_; };
    session.schema().component<Stats>("game.stats", "stats").property("points", &Stats::points_);
    const auto entity = scene().create_entity();
    const auto id = entity.get_component<IDComponent>().id_;
    doc.add_component<Stats>(entity);
    doc.set_component(entity, Stats{ 42, "original" });
    doc.edit_component(entity, session.schema().binding(typeid(Stats)), [](auto draft) {
        draft.set(Stats{ 1, "changed" });
        return true;
    });
    doc.remove_component<Stats>(entity);
    doc.destroy_entity(entity);
    struct Other { int counter_; };
    session.schema().component<Other>("game.other", "other");
    ASSERT_TRUE(doc.undo());
    const auto restored = scene().find_by_id(id);
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(restored.get_component<Stats>().note_, "changed");
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(restored.get_component<Stats>().note_, "original");
    EXPECT_EQ(restored.get_component<Stats>().points_, 42);
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(restored.get_component<Stats>().points_, 1);
}

TEST_F(DocumentHistory, RejectsUnsupportedSnapshotsWithoutMutatingOrLosingRedo) {
    struct Cache { std::unique_ptr<int> value_; };
    struct Unknown { int value_; };
    session.schema().component<Cache>("game.cache", "cache");
    auto entity = scene().create_entity();
    doc.set_component(entity, TagComponent{ "New" });
    doc.undo();
    const auto revision = doc.scene_revision();
    EXPECT_THROW(doc.add_component<Cache>(entity), std::logic_error);
    entity.add_component<Cache>().value_ = std::make_unique<int>(5);
    EXPECT_THROW(doc.edit_component(entity, session.schema().binding(typeid(Cache)), [](auto) { return true; }), std::logic_error);
    EXPECT_THROW(doc.remove_component<Cache>(entity), std::logic_error);
    EXPECT_THROW(doc.destroy_entity(entity), std::logic_error);
    EXPECT_EQ(*entity.get_component<Cache>().value_, 5);
    entity.remove_component<Cache>();
    entity.add_component<Unknown>();
    EXPECT_THROW(doc.destroy_entity(entity), std::logic_error);
    EXPECT_TRUE(entity.has_component<Unknown>());
    EXPECT_THROW(doc.duplicate_entity(entity), std::logic_error);
    EXPECT_EQ(doc.scene_revision(), revision);
    EXPECT_FALSE(doc.scene_dirty());
    EXPECT_TRUE(doc.can_redo());
}

TEST_F(DocumentHistory, BatchFailureRollsBackSelectionAndDoesNotPermitDocumentTransitions) {
    const auto entity = scene().create_entity();
    session.select(entity);
    EXPECT_THROW(doc.transaction("Broken", [&] {
        doc.create_entity();
        EXPECT_THROW(doc.new_scene(), std::logic_error);
        EXPECT_THROW(doc.save_scene(), std::logic_error);
        EXPECT_THROW(session.begin_play(), std::logic_error);
        doc.add_component<LightComponent>(entity);
        doc.add_component<LightComponent>(entity);
    }), std::logic_error);
    EXPECT_EQ(session.selected_entity(), entity);
    EXPECT_FALSE(entity.has_component<LightComponent>());
    EXPECT_FALSE(doc.scene_dirty());
    EXPECT_FALSE(doc.can_undo());
    doc.transaction("Create Lights", [&] {
        for (int i = 0; i < 3; ++i) doc.add_component<LightComponent>(doc.create_entity());
    });
    EXPECT_EQ(doc.undo_label(), "Create Lights");
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(scene().registry().view<TagComponent>().size(), 1u);
    EXPECT_EQ(session.selected_entity(), entity);
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(scene().registry().view<LightComponent>().size(), 3u);
}

TEST_F(DocumentHistory, SavepointsSurviveFailedIOAndPlayButNotSceneOrProjectReplacement) {
    const auto dir = std::filesystem::temp_directory_path() / base::UUID::generate().to_string();
    vulcal::asset::AssetManager assets;
    editor::ProjectSession projects(session, assets);
    std::filesystem::create_directory(dir);
    projects.create(dir, "Test");
    const auto entity = doc.create_entity();
    const auto path = dir / "assets" / "test.vscene";
    doc.save_scene_as(path);
    doc.set_component(entity, TagComponent{ "Changed" });
    EXPECT_THROW(doc.save_scene_as(dir / "missing" / "save.vscene"), std::runtime_error);
    EXPECT_THROW(doc.open_scene(dir / "missing.vscene"), std::runtime_error);
    session.begin_play();
    EXPECT_FALSE(doc.can_undo());
    EXPECT_FALSE(doc.undo());
    EXPECT_THROW(doc.transaction("Blocked", [] {}), std::logic_error);
    session.end_play();
    ASSERT_TRUE(doc.undo());
    EXPECT_FALSE(doc.scene_dirty());
    EXPECT_TRUE(doc.can_redo());
    doc.set_component(entity, TagComponent{});
    ASSERT_TRUE(doc.redo());
    ASSERT_TRUE(doc.scene_dirty());
    doc.save_scene();
    doc.undo();
    doc.set_component(entity, TagComponent{ "Branch" });
    EXPECT_TRUE(doc.scene_dirty());
    EXPECT_FALSE(doc.can_redo());
    doc.open_scene(path);
    EXPECT_FALSE(doc.scene_dirty());
    EXPECT_FALSE(doc.can_undo());
    doc.create_entity();
    projects.open(dir / "Test.vproj");
    EXPECT_FALSE(doc.can_undo());
    EXPECT_FALSE(doc.scene_dirty());
    std::filesystem::remove_all(dir);
}

TEST_F(DocumentHistory, ContinuousPreviewsCommitOnceCancelAndIgnoreRoundTrips) {
    const auto entity = scene().create_entity();
    const auto preview = [&](float x) {
        TransformComponent transform;
        transform.translation_.x = x;
        doc.set_component(entity, transform, { "tool", true, false, "Move Entity" });
        doc.end_edit_frame();
    };
    preview(1);
    preview(2);
    EXPECT_EQ(entity.get_component<TransformComponent>().translation_.x, 2);
    EXPECT_TRUE(doc.scene_dirty());
    doc.cancel_interaction();
    EXPECT_EQ(entity.get_component<TransformComponent>().translation_.x, 0);
    EXPECT_FALSE(doc.scene_dirty());
    preview(1);
    preview(0);
    doc.finish_interaction();
    EXPECT_FALSE(doc.can_undo());
    preview(2);
    preview(3);
    doc.end_edit_frame(); // owner disappeared
    EXPECT_EQ(doc.undo_label(), "Move Entity");
    ASSERT_TRUE(doc.undo());
    EXPECT_FALSE(doc.can_undo());
    EXPECT_EQ(entity.get_component<TransformComponent>().translation_.x, 0);
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(entity.get_component<TransformComponent>().translation_.x, 3);
    preview(4);
    session.select(entity);
    EXPECT_FALSE(doc.interacting());
    preview(5);
    session.begin_play();
    EXPECT_FALSE(doc.interacting());
    session.end_play();
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(entity.get_component<TransformComponent>().translation_.x, 4);
}

TEST_F(DocumentHistory, FailedCancellationBlocksEditsSaveAndPlayUntilReplacement) {
    struct Counter { int value_; };
    struct Policy {
        static int capture(const Counter& value) { return value.value_; }
        static Counter restore(int state) {
            if (state < 0) throw std::runtime_error("Cannot restore counter");
            return { state };
        }
    };
    session.schema().component<Counter, Policy>("test.counter", "counter");
    const auto entity = scene().create_entity();
    entity.add_component<Counter>(Counter{ -1 });
    EXPECT_THROW(doc.transaction("Broken", [&] {
        doc.set_component(entity, Counter{ 1 });
        return editor::EditDecision::Cancel;
    }), std::runtime_error);
    EXPECT_TRUE(doc.history_faulted());
    EXPECT_TRUE(doc.scene_dirty());
    EXPECT_THROW(doc.create_entity(), std::logic_error);
    EXPECT_THROW(doc.set_component(entity, Counter{ 2 }), std::logic_error);
    EXPECT_THROW(doc.save_scene(), std::logic_error);
    EXPECT_THROW(session.begin_play(), std::logic_error);
    doc.set_scene(std::make_unique<Scene>());
    EXPECT_FALSE(doc.history_faulted());
    EXPECT_FALSE(doc.scene_dirty());
    doc.create_entity();
    ASSERT_TRUE(doc.undo());
    EXPECT_TRUE(scene().registry().view<IDComponent>().empty());
}

TEST_F(DocumentHistory, ExplicitInteractionGroupsEntitiesComponentsAndRepeatedFrames) {
    const auto a = scene().create_entity();
    const auto b = scene().create_entity();
    b.add_component<LightComponent>();
    auto tool = doc.begin_interaction("Move Lights");
    TransformComponent moved;
    for (int frame = 1; frame <= 10; ++frame) {
        moved.translation_.x = frame;
        tool.set_component(a, moved);
        tool.set_component(b, moved);
        tool.edit_component(b, session.schema().binding(typeid(LightComponent)), [frame](auto draft) {
            draft.set(LightComponent{ .intensity_ = frame * 3.0f });
            return true;
        });
        EXPECT_EQ(a.get_component<TransformComponent>(), moved);
        EXPECT_EQ(b.get_component<LightComponent>().intensity_, frame * 3);
        EXPECT_TRUE(doc.scene_dirty());
        EXPECT_FALSE(doc.can_undo());
        doc.end_edit_frame();
    }
    doc.end_edit_frame(); // Explicit tools need not submit every frame.
    ASSERT_TRUE(tool.active());
    tool.commit();
    EXPECT_FALSE(tool.active());
    EXPECT_EQ(doc.undo_label(), "Move Lights");
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(a.get_component<TransformComponent>(), TransformComponent{});
    EXPECT_EQ(b.get_component<TransformComponent>(), TransformComponent{});
    EXPECT_EQ(b.get_component<LightComponent>(), LightComponent{});
    EXPECT_FALSE(doc.scene_dirty());
    EXPECT_FALSE(doc.can_undo());
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(a.get_component<TransformComponent>(), moved);
    EXPECT_EQ(b.get_component<TransformComponent>(), moved);
    EXPECT_EQ(b.get_component<LightComponent>().intensity_, 30);
}

TEST_F(DocumentHistory, ExplicitCancelRoundTripsAndAbandonedToolsKeepTheRedoBranch) {
    const auto a = scene().create_entity();
    const auto b = scene().create_entity();
    doc.create_entity();
    ASSERT_TRUE(doc.undo());
    for (int action = 0; action < 3; ++action) {
        auto tool = doc.begin_interaction("Rename Pair");
        tool.set_component(a, TagComponent{ "A" });
        tool.set_component(b, TagComponent{ "B" });
        if (action == 0) tool.cancel();
        if (action == 1) {
            tool.set_component(a, TagComponent{});
            tool.set_component(b, TagComponent{});
            EXPECT_FALSE(doc.scene_dirty());
            tool.commit();
        }
        // The third handle is abandoned without an explicit decision.
    }
    EXPECT_FALSE(doc.interacting());
    EXPECT_EQ(a.get_component<TagComponent>(), TagComponent{});
    EXPECT_EQ(b.get_component<TagComponent>(), TagComponent{});
    EXPECT_FALSE(doc.scene_dirty());
    EXPECT_TRUE(doc.redo());
}

TEST_F(DocumentHistory, FailedPreviewUpdateCancelsTheWholeToolAndInvalidatesTheHandle) {
    const auto a = scene().create_entity();
    const auto b = scene().create_entity();
    auto tool = doc.begin_interaction("Preview");
    tool.set_component(a, TagComponent{ "A" });
    tool.set_component(b, TagComponent{ "B" });
    EXPECT_THROW(tool.set_component(b, LightComponent{}), std::out_of_range);
    EXPECT_FALSE(tool.active());
    EXPECT_FALSE(doc.scene_dirty());
    EXPECT_EQ(a.get_component<TagComponent>(), TagComponent{});
    EXPECT_EQ(b.get_component<TagComponent>(), TagComponent{});
    auto next = doc.begin_interaction("Next");
    next.set_component(a, TagComponent{ "New" });
    EXPECT_THROW(tool.set_component(b, TagComponent{}), std::logic_error);
    tool.cancel();
    EXPECT_TRUE(next.active());
    EXPECT_EQ(a.get_component<TagComponent>().name_, "New");
    session.select(a);
    EXPECT_FALSE(next.active());
    EXPECT_EQ(doc.undo_label(), "Next");
    ASSERT_TRUE(doc.undo());
    EXPECT_FALSE(doc.scene_dirty());
}

TEST_F(DocumentHistory, ExplicitToolsDoNotOutliveDocumentTransitionsOrEnterTransactions) {
    const auto entity = scene().create_entity();
    doc.transaction("No preview", [&] {
        EXPECT_THROW((void)doc.begin_interaction("Preview"), std::logic_error);
    });
    auto tool = doc.begin_interaction("Rename");
    tool.set_component(entity, TagComponent{ "Player" });
    session.begin_play();
    EXPECT_FALSE(tool.active());
    EXPECT_THROW((void)doc.begin_interaction("Preview"), std::logic_error);
    session.end_play();
    EXPECT_EQ(doc.undo_label(), "Rename");
    tool = doc.begin_interaction("Discard");
    doc.new_scene();
    EXPECT_FALSE(tool.active());
    EXPECT_FALSE(doc.scene_dirty());
    {
        editor::EditorSession other;
        other.document().new_scene();
        tool = other.document().begin_interaction("Other");
    }
    EXPECT_FALSE(tool.active());
    tool.commit();
}

} // namespace
