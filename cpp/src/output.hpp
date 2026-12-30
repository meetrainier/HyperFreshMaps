#pragma once

#include <filesystem>
#include <optional>

#include "hfm/tile.hpp"

namespace hfm {

nlohmann::json build_directory(const std::filesystem::path& input,
                               const std::filesystem::path& destination, const BuildConfig& config);
nlohmann::json inspect_directory(const std::filesystem::path& inventory, std::optional<TileKey> key);

} // namespace hfm
