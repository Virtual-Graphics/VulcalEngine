#pragma once

#include <string>

namespace vulcal::serialization {

// Missing keys keep the value already on the object. A present key must still decode.
struct OptionalField {};

// Name of a registered enumerator, only for formats with a defined fallback.
struct EnumFallback {
    std::string name_;
};

} // namespace vulcal::serialization
