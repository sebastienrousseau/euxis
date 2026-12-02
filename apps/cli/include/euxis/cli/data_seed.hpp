// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief The data folder a release ships (playbooks, agents, schemas)
///        and seeding the user's data folder from it on first run.
#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace euxis::cli {

/// The running executable, symlinks resolved; empty when unknown.
[[nodiscard]] auto executable_path() -> std::filesystem::path;

/// The data folder shipped with the executable at `exe`:
/// `<dir>/../share/euxis/data` (.deb, .rpm, Homebrew) or
/// `<dir>/share/euxis/data` (release tarball, container image), where
/// `<dir>` holds `exe`. Only a folder with config/playbooks counts.
[[nodiscard]] auto find_shipped_data(const std::filesystem::path& exe)
    -> std::optional<std::filesystem::path>;

struct SeedResult {
    std::size_t copied{0};  ///< files copied into the data folder
};

/// Copy into `data` every regular file of `shipped` that `data` lacks,
/// never overwriting and never following a symlink, and record
/// `version` in `data/.euxis-seeded-version`. Runs when `data` has no
/// config/playbooks (first run) or carries a stamp from another
/// version (an upgrade adds the new files); otherwise copies nothing,
/// so a data folder euxis did not seed is never written to.
[[nodiscard]] auto seed_data(const std::filesystem::path& shipped,
                             const std::filesystem::path& data, std::string_view version)
    -> std::expected<SeedResult, std::string>;

}  // namespace euxis::cli
