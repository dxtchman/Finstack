#pragma once

// nlohmann/json, vendored in core/third_party. Exceptions stay on: the command bus turns them into Parse errors.
#include <nlohmann/json.hpp>

namespace firefin {
using Json = nlohmann::json;
} // namespace firefin
