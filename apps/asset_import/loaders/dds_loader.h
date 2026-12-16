#pragma once

#include "render/resources/texture_data.h"

#include <cstddef>
#include <filesystem>
#include <span>

namespace apps::asset_import {

bool is_dds_bytes(std::span<const std::byte> data) noexcept;

vulchovy::render::TextureData load_dds_from_memory(
    std::span<const std::byte> data,
    bool srgb,
    vulchovy::render::TextureWrap wrap_u  = vulchovy::render::TextureWrap::ClampToEdge,
    vulchovy::render::TextureWrap wrap_v  = vulchovy::render::TextureWrap::ClampToEdge,
    vulchovy::render::TextureFilter min_f = vulchovy::render::TextureFilter::Linear,
    vulchovy::render::TextureFilter mag_f = vulchovy::render::TextureFilter::Linear);

vulchovy::render::TextureData load_dds_from_file(
    const std::filesystem::path& path,
    bool srgb,
    vulchovy::render::TextureWrap wrap_u  = vulchovy::render::TextureWrap::ClampToEdge,
    vulchovy::render::TextureWrap wrap_v  = vulchovy::render::TextureWrap::ClampToEdge,
    vulchovy::render::TextureFilter min_f = vulchovy::render::TextureFilter::Linear,
    vulchovy::render::TextureFilter mag_f = vulchovy::render::TextureFilter::Linear);

} // namespace apps::asset_import
