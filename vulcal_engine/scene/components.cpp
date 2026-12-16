#include "scene/components.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace vulcal::scene {

glm::mat4 TransformComponent::matrix() const {
    glm::mat4 transform = glm::translate(glm::mat4(1.0f), translation_);
    const float len2    = glm::dot(rotation_, rotation_);
    const glm::quat q   = len2 > 0.0f ? glm::normalize(rotation_) : glm::quat{ 1.0f, 0.0f, 0.0f, 0.0f };
    transform *= glm::mat4_cast(q);
    return glm::scale(transform, scale_);
}

} // namespace vulcal::scene
