// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief Writing a file that holds a secret (signing keys, auth tokens).
#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace euxis::cli {

/// Write `content` to `path`, readable and writable by the owner only,
/// atomically: into a new file next to it, created with
/// O_CREAT | O_EXCL | O_NOFOLLOW and mode 0600 (so it is never wider,
/// whatever the umask), synced, then renamed over `path`. A symlink at
/// `path` is replaced, never followed. Creates missing parent folders.
[[nodiscard]] auto write_secret_file(const std::filesystem::path& path, std::string_view content)
    -> std::expected<void, std::string>;

}  // namespace euxis::cli
