// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief A deterministic .tar.gz writer for evidence packs.
#pragma once

#include <string>
#include <vector>

namespace euxis::cli {

/// One file of the pack: a name shorter than 100 bytes and its bytes.
struct PackFile {
    std::string name;
    std::string content;
};

/// The files as a ustar archive in gzip, in the given order. Every
/// timestamp, owner and mode is fixed and the deflate blocks are
/// stored (uncompressed), so equal inputs give equal bytes and the
/// pack's digest depends only on its content. Throws
/// std::length_error for a name of 100 bytes or more.
[[nodiscard]] auto tar_gz(const std::vector<PackFile>& files) -> std::string;

}  // namespace euxis::cli
