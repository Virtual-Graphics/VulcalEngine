#include "scene/scene_debug_draw.h"

#include "base/math.h"
#include "render/debug_draw.h"
#include "scene/components.h"
#include "scene/scene.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

namespace vulcal::scene {
namespace {

constexpr int kCircleSegments = 24;
constexpr float kTwoPi        = glm::two_pi<float>();
constexpr float kMinExtent    = 0.01f;

} // namespace

void draw_scene_debug(const Scene& scene, const SceneDebugDrawOptions& options) {
    if (options.colliders_3d) {
        draw_colliders_3d(scene);
    }
}

void draw_colliders_3d(const Scene& scene) {
    const auto& registry = scene.registry();
    for (auto entity: registry.view<Collider3DComponent>()) {
        const auto& collider      = registry.get<Collider3DComponent>(entity);
        const glm::mat4 world_mat = scene.world_transform(entity);
        const auto trs            = base::math::decompose_trs(world_mat).value_or(base::math::TRS{});

        const glm::vec3 pos       = trs.translation_;
        const glm::quat rot       = base::math::safe_normalize(trs.rotation_);
        const glm::vec3 abs_scale = glm::max(glm::abs(trs.scale_), glm::vec3(kMinExtent));
        const glm::vec3 center    = pos + rot * (collider.offset_ * trs.scale_);
        const glm::vec4 color     = collider.is_trigger_
                                            ? glm::vec4{ 0.2f, 0.85f, 1.0f, 1.0f }
                                            : glm::vec4{ 0.2f, 0.95f, 0.3f, 1.0f };

        auto to_world    = [&](const glm::vec3& local) { return center + rot * local; };
        auto draw_circle = [&](const glm::vec3& c_local, const glm::vec3& axis_u, const glm::vec3& axis_v, float r) {
            for (int i = 0; i < kCircleSegments; ++i) {
                const float a0     = kTwoPi * static_cast<float>(i) / static_cast<float>(kCircleSegments);
                const float a1     = kTwoPi * static_cast<float>(i + 1) / static_cast<float>(kCircleSegments);
                const glm::vec3 p0 = to_world(c_local + (axis_u * std::cos(a0) + axis_v * std::sin(a0)) * r);
                const glm::vec3 p1 = to_world(c_local + (axis_u * std::cos(a1) + axis_v * std::sin(a1)) * r);
                vulchovy::render::DebugDraw::draw_line(p0, p1, color);
            }
        };

        switch (collider.shape_) {
            case Collider3DShape::Box: {
                const glm::vec3 h          = glm::max(collider.half_extents_ * abs_scale, glm::vec3(kMinExtent));
                const glm::vec3 corners[8] = {
                    to_world({ -h.x, -h.y, -h.z }), to_world({  h.x, -h.y, -h.z }),
                    to_world({  h.x,  h.y, -h.z }), to_world({ -h.x,  h.y, -h.z }),
                    to_world({ -h.x, -h.y,  h.z }), to_world({  h.x, -h.y,  h.z }),
                    to_world({  h.x,  h.y,  h.z }), to_world({ -h.x,  h.y,  h.z }),
                };
                constexpr int edges[12][2] = {
                    { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 },
                    { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 },
                    { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 },
                };
                for (const auto& e: edges) {
                    vulchovy::render::DebugDraw::draw_line(corners[e[0]], corners[e[1]], color);
                }
                break;
            }
            case Collider3DShape::Sphere: {
                const float r = std::max(collider.radius_ * std::max({ abs_scale.x, abs_scale.y, abs_scale.z }), kMinExtent);
                draw_circle({ 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, r);
                draw_circle({ 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, r);
                draw_circle({ 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, r);
                break;
            }
            case Collider3DShape::Capsule: {
                const float r        = std::max(collider.radius_ * std::max(abs_scale.x, abs_scale.z), kMinExtent);
                const float total_h  = std::max(collider.height_ * abs_scale.y, r * 2.0f);
                const float half_seg = std::max(0.0f, total_h * 0.5f - r);
                const glm::vec3 top{ 0.0f, half_seg, 0.0f };
                const glm::vec3 bot{ 0.0f, -half_seg, 0.0f };
                draw_circle(top, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, r);
                draw_circle(bot, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, r);

                const glm::vec3 rail_dirs[4] = {
                    { r, 0.0f, 0.0f }, { -r, 0.0f, 0.0f }, { 0.0f, 0.0f, r }, { 0.0f, 0.0f, -r }
                };
                for (const auto& d: rail_dirs) {
                    vulchovy::render::DebugDraw::draw_line(to_world(bot + d), to_world(top + d), color);
                }

                constexpr int kHalfSegs = kCircleSegments / 2;
                constexpr float kPi     = glm::pi<float>();
                for (int i = 0; i < kHalfSegs; ++i) {
                    const float a0 = kPi * static_cast<float>(i) / static_cast<float>(kHalfSegs);
                    const float a1 = kPi * static_cast<float>(i + 1) / static_cast<float>(kHalfSegs);
                    vulchovy::render::DebugDraw::draw_line(
                        to_world(top + glm::vec3{ std::cos(a0) * r, std::sin(a0) * r, 0.0f }),
                        to_world(top + glm::vec3{ std::cos(a1) * r, std::sin(a1) * r, 0.0f }), color);
                    vulchovy::render::DebugDraw::draw_line(
                        to_world(top + glm::vec3{ 0.0f, std::sin(a0) * r, std::cos(a0) * r }),
                        to_world(top + glm::vec3{ 0.0f, std::sin(a1) * r, std::cos(a1) * r }), color);
                    vulchovy::render::DebugDraw::draw_line(
                        to_world(bot + glm::vec3{ std::cos(a0) * r, -std::sin(a0) * r, 0.0f }),
                        to_world(bot + glm::vec3{ std::cos(a1) * r, -std::sin(a1) * r, 0.0f }), color);
                    vulchovy::render::DebugDraw::draw_line(
                        to_world(bot + glm::vec3{ 0.0f, -std::sin(a0) * r, std::cos(a0) * r }),
                        to_world(bot + glm::vec3{ 0.0f, -std::sin(a1) * r, std::cos(a1) * r }), color);
                }
                break;
            }
        }
    }
}

} // namespace vulcal::scene
