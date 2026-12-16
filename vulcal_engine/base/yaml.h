#pragma once

#include <cstddef>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <yaml-cpp/yaml.h>

namespace base::yaml {

template<glm::length_t N>
glm::vec<N, float> read_vec_values(const YAML::Node& values, std::string_view key) {
    if (!values.IsSequence() || values.size() != static_cast<std::size_t>(N)) {
        throw std::runtime_error(std::string("YAML field must contain ") + std::to_string(N) + " values: " + std::string(key));
    }
    glm::vec<N, float> result{};
    for (glm::length_t i = 0; i < N; ++i) result[i] = values[i].as<float>();
    return result;
}

template<glm::length_t N>
glm::vec<N, float> read_vec(const YAML::Node& node, const char* key) {
    return read_vec_values<N>(node[key], key);
}

template<glm::length_t N>
YAML::Node write_vec(const glm::vec<N, float>& value) {
    YAML::Node data(YAML::NodeType::Sequence);
    data.SetStyle(YAML::EmitterStyle::Flow);
    for (glm::length_t i = 0; i < N; ++i) data.push_back(value[i]);
    return data;
}

inline glm::quat read_quat_values(const YAML::Node& values, std::string_view key) {
    const auto v    = read_vec_values<4>(values, key);
    const glm::quat q{ v.w, v.x, v.y, v.z };
    const float len2 = glm::dot(q, q);
    if (len2 <= 0.0f) {
        throw std::runtime_error("YAML quaternion must be non-zero: " + std::string(key));
    }
    return glm::normalize(q);
}

inline YAML::Node write_quat(const glm::quat& value) {
    return write_vec(glm::vec4{ value.x, value.y, value.z, value.w });
}

} // namespace base::yaml
