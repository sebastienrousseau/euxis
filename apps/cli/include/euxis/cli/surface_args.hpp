// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief Argument parsing shared by check, triage, review and compare.
#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace euxis::cli::cmd {

/// The one target and the flags forwarded to the playbook.
struct ParsedArgs {
    std::string target;
    std::vector<std::string> passthrough;
};

/// Parse args; flags in `mode_flags` are accepted and left to the
/// caller. Unknown flags, a second positional and --format without a
/// value are errors (the caller exits 64).
[[nodiscard]] auto parse_common(const std::vector<std::string>& args,
                                const std::vector<std::string>& mode_flags = {})
    -> std::expected<ParsedArgs, std::string>;

/// check's verification mode (the last mode flag wins) and --enrich.
[[nodiscard]] auto check_mode(const std::vector<std::string>& args) -> std::pair<std::string, bool>;

/// Print "euxis <command>: <message>" to stderr; return 64.
auto usage_error(std::string_view command, const std::string& message) -> int;

}  // namespace euxis::cli::cmd
