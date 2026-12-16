#include "asset/res/audio_asset.h"

#include "base/binary_io.h"
#include "base/logger.h"
#include "base/path_utils.h"
#include "resource/directory_provider.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>

namespace vulcal::asset {
namespace {

constexpr std::array<char, 8> magic{ 'V', 'U', 'L', 'A', 'U', 'D', 'I', 'O' };
constexpr std::uint32_t version = 1;
// magic(8) + version(4) + format(4) + flags(4) + data_size(8) = 28
constexpr std::uint64_t header_size =
    magic.size() + 3 * sizeof(std::uint32_t) + sizeof(std::uint64_t);

bool parse_format(std::uint32_t raw, AudioFormat& out) noexcept {
    switch (static_cast<AudioFormat>(raw)) {
        case AudioFormat::Wav:
        case AudioFormat::Mp3:
        case AudioFormat::Ogg:
        case AudioFormat::Flac:
            out = static_cast<AudioFormat>(raw);
            return true;
        default:
            return false;
    }
}

void validate(const AudioData& audio) {
    AudioFormat checked{};
    if (!parse_format(static_cast<std::uint32_t>(audio.format_), checked)) {
        throw std::invalid_argument("Unsupported audio format");
    }
    if (audio.encoded_bytes_.empty()) {
        throw std::invalid_argument("Audio data cannot be empty");
    }
}

} // namespace

AudioData AudioAsset::read(const std::filesystem::path& path) {
    base::log::debug("[asset][audio] reading {}", path.string());
    const auto absolute = std::filesystem::absolute(path);
    const resource::DirectoryProvider resources(absolute.parent_path());
    return read(resources.read_binary(base::path_to_utf8(absolute.filename())));
}

AudioData AudioAsset::read(std::span<const std::byte> data) {
    const std::string bytes(reinterpret_cast<const char*>(data.data()), data.size());
    std::istringstream input(bytes, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Could not read runtime audio data");
    }

    std::array<char, magic.size()> file_magic{};
    input.read(file_magic.data(), static_cast<std::streamsize>(file_magic.size()));
    if (!input || file_magic != magic) {
        throw std::runtime_error("Invalid runtime audio data");
    }
    if (base::binary::read_u32_le(input) != version) {
        throw std::runtime_error("Unsupported runtime audio version");
    }

    const auto raw_format = base::binary::read_u32_le(input);
    const auto flags      = base::binary::read_u32_le(input);
    const auto data_size  = base::binary::read_u64_le(input);

    AudioFormat format{};
    if (!parse_format(raw_format, format)) {
        throw std::runtime_error("Unsupported runtime audio format");
    }
    if ((flags & ~1u) != 0u) {
        throw std::runtime_error("Unsupported runtime audio flags");
    }
    if (data_size == 0 || data.size() < header_size || data.size() - header_size != data_size ||
        data_size > std::numeric_limits<std::size_t>::max()) {
        throw std::runtime_error("Invalid runtime audio file size");
    }

    AudioData audio;
    audio.format_ = format;
    audio.stream_ = (flags & 1u) != 0u;
    audio.encoded_bytes_.resize(static_cast<std::size_t>(data_size));
    input.read(reinterpret_cast<char*>(audio.encoded_bytes_.data()), static_cast<std::streamsize>(data_size));
    if (!input) {
        throw std::runtime_error("Could not read runtime audio payload");
    }

    base::log::debug("[asset][audio] read runtime data (version {}, {} bytes, stream={})",
                     version, data_size, audio.stream_);
    return audio;
}

void AudioAsset::write(const std::filesystem::path& path, const AudioData& audio) {
    validate(audio);
    base::log::debug("[asset][audio] writing {} (version {}, {} bytes)",
                     path.string(), version, audio.encoded_bytes_.size());

    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path());
    }

    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        throw std::runtime_error("Could not create runtime audio file: " + path.string());
    }

    output.write(magic.data(), static_cast<std::streamsize>(magic.size()));
    base::binary::write_u32_le(output, version);
    base::binary::write_u32_le(output, static_cast<std::uint32_t>(audio.format_));
    base::binary::write_u32_le(output, audio.stream_ ? 1u : 0u);
    base::binary::write_u64_le(output, audio.encoded_bytes_.size());
    output.write(reinterpret_cast<const char*>(audio.encoded_bytes_.data()),
                 static_cast<std::streamsize>(audio.encoded_bytes_.size()));
    if (!output) {
        throw std::runtime_error("Could not write runtime audio file: " + path.string());
    }
}

} // namespace vulcal::asset
