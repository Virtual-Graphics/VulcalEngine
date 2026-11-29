#pragma once

#include "render/resources/material.h"

#include <filesystem>
#include <span>

namespace vulcal::asset {

class MaterialAsset {
public:
    static vulchovy::render::Material read(const std::filesystem::path& path);
    static vulchovy::render::Material read(std::span<const std::byte> data);
    static void write(const std::filesystem::path& path, const vulchovy::render::Material& material);
};

} // namespace vulcal::asset
