// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief A Finding as JSON, losslessly (the scan cache stores these).
#pragma once

#include "euxis/security/finding.hpp"

#include <nlohmann/json.hpp>

#include <expected>
#include <string>

namespace euxis::security {

/// Every field of `finding`, including related locations, fixes and
/// ensemble votes; produced_at as milliseconds since the epoch.
[[nodiscard]] auto to_json(const Finding& finding) -> nlohmann::json;

/// The Finding to_json() wrote, or why `j` is not one (a cache entry
/// that fails here is treated as a miss, not as "no findings").
[[nodiscard]] auto finding_from_json(const nlohmann::json& j)
    -> std::expected<Finding, std::string>;

}  // namespace euxis::security
