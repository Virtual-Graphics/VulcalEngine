#include "scene/components.h"

#include "base/math.h"

namespace vulcal::scene {

glm::mat4 TransformComponent::matrix() const {
    return base::math::compose_trs(translation_, rotation_, scale_);
}

} // namespace vulcal::scene
