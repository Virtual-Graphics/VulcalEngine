#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace vulcal::asset {

enum class AudioFormat : std::uint32_t {
    Wav  = 1,
    Mp3  = 2,
    Ogg  = 3,
    Flac = 4,
};

struct AudioData {
    AudioFormat format_ = AudioFormat::Wav;
    bool stream_        = false;
    std::vector<std::uint8_t> encoded_bytes_;
};

class AudioAsset {
public:
    static AudioData read(const std::filesystem::path& path);
    static AudioData read(std::span<const std::byte> data);
    static void write(const std::filesystem::path& path, const AudioData& audio);
};

} // namespace vulcal::asset
