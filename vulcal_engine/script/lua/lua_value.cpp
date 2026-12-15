#include "script/lua/lua_value.h"

#include <charconv>
#include <cstdint>
#include <stdexcept>

namespace vulcal::script::lua {

base::UUID parse_uuid(const std::string& value) {
    if (value.empty()) throw std::invalid_argument("UUID string is empty");

    std::uint64_t parsed = 0;
    const auto* begin    = value.data();
    const auto* end      = begin + value.size();
    const auto result    = std::from_chars(begin, end, parsed);
    if (result.ec != std::errc{} || result.ptr != end) {
        throw std::invalid_argument("invalid UUID string: " + value);
    }
    return base::UUID{ parsed };
}

} // namespace vulcal::script::lua
