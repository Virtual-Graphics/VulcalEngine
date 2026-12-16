#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <optional>

namespace base::math {

struct TRS {
    glm::vec3 translation_{ 0.0f };
    glm::quat rotation_{ 1.0f, 0.0f, 0.0f, 0.0f };
    glm::vec3 scale_{ 1.0f };
};

inline glm::quat safe_normalize(const glm::quat& q) {
    const float len2 = glm::dot(q, q);
    return len2 > 0.0f ? glm::normalize(q) : glm::quat{ 1.0f, 0.0f, 0.0f, 0.0f };
}

glm::mat4 compose_trs(const glm::vec3& translation, const glm::quat& rotation, const glm::vec3& scale);
std::optional<TRS> decompose_trs(const glm::mat4& matrix);

} // namespace base::math
