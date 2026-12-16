#include "base/math.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/matrix_decompose.hpp>

namespace base::math {

glm::mat4 compose_trs(const glm::vec3& translation, const glm::quat& rotation, const glm::vec3& scale) {
    glm::mat4 transform = glm::translate(glm::mat4(1.0f), translation);
    transform *= glm::mat4_cast(safe_normalize(rotation));
    return glm::scale(transform, scale);
}

std::optional<TRS> decompose_trs(const glm::mat4& matrix) {
    glm::vec3 scale_out{ 1.0f };
    glm::quat orientation{ 1.0f, 0.0f, 0.0f, 0.0f };
    glm::vec3 translation_out{ 0.0f };
    glm::vec3 skew{ 0.0f };
    glm::vec4 perspective{ 0.0f };
    if (!glm::decompose(matrix, scale_out, orientation, translation_out, skew, perspective)) {
        return std::nullopt;
    }
    return TRS{
        .translation_ = translation_out,
        .rotation_    = safe_normalize(orientation),
        .scale_       = scale_out,
    };
}

} // namespace base::math
