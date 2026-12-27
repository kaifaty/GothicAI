#pragma once

#include <cstdint>
#include <string>
#include <variant>

namespace modkit {

using ItemPropValue = std::variant<int64_t, double, bool, std::string>;

} // namespace modkit
