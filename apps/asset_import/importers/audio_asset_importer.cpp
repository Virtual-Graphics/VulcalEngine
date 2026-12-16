#include "asset_import/importers/audio_asset_importer.h"

#include "asset/asset_library.h"
#include "asset/res/audio_asset.h"
#include "asset_import/meta_data.h"
#include "base/logger.h"
#include "base/string_utils.h"

#include <fstream>
#include <stdexcept>
#include <string>

namespace apps::asset_import {
namespace {

vulcal::asset::AudioFormat parse_audio_extension(const std::string& extension) {
    if (extension == ".wav")  return vulcal::asset::AudioFormat::Wav;
    if (extension == ".mp3")  return vulcal::asset::AudioFormat::Mp3;
    if (extension == ".ogg")  return vulcal::asset::AudioFormat::Ogg;
    if (extension == ".flac") return vulcal::asset::AudioFormat::Flac;
    throw std::invalid_argument("Unsupported audio source extension: " + extension);
}

} // namespace

vulcal::asset::AudioAssetID AudioAssetImporter::import(
    const std::filesystem::path& source_file,
    const std::filesystem::path& project_dir,
    const std::filesystem::path& runtime_asset_dir
) {
    base::log::debug(
        "[asset][import][audio] importing {} (project: {}, runtime: {})",
        source_file.string(),
        project_dir.string(),
        runtime_asset_dir.string()
    );

    const auto extension = base::lowercase_extension(source_file);
    const auto format    = parse_audio_extension(extension);
    validate_source_file(source_file, project_dir, extension, "audio");

    std::ifstream input(source_file, std::ios::binary | std::ios::ate);
    if (!input) {
        throw std::runtime_error("Could not open audio source file: " + source_file.string());
    }
    const auto size = input.tellg();
    if (size <= 0) {
        throw std::runtime_error("Audio source file is empty: " + source_file.string());
    }

    vulcal::asset::AudioData audio;
    audio.format_ = format;
    // Mark larger files (> 512 KB) as stream candidates.
    audio.stream_ = static_cast<std::size_t>(size) > (512u * 1024u);
    audio.encoded_bytes_.resize(static_cast<std::size_t>(size));
    input.seekg(0, std::ios::beg);
    input.read(reinterpret_cast<char*>(audio.encoded_bytes_.data()), size);
    if (!input) {
        throw std::runtime_error("Could not read audio source file: " + source_file.string());
    }

    const auto meta     = metadata_path(source_file);
    const auto metadata = metadata_for_source(source_file, vulcal::asset::AssetType::Audio);
    const vulcal::asset::AudioAssetID id{ metadata.id };

    std::filesystem::create_directories(runtime_asset_dir);
    const auto runtime_file = vulcal::asset::AssetLibrary{ runtime_asset_dir }.audio_path(id);
    vulcal::asset::AudioAsset::write(runtime_file, audio);

    const bool has_metadata = std::filesystem::exists(meta);
    if (!has_metadata) {
        write_metadata(meta, metadata);
    }

    base::log::info(
        "[asset][import][audio] {} {} as asset {} -> {} ({} bytes)",
        has_metadata ? "reimported" : "imported",
        source_file.string(),
        id.to_string(),
        runtime_file.string(),
        audio.encoded_bytes_.size()
    );
    return id;
}

} // namespace apps::asset_import
