// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief Argument parsing shared by check, triage, review and compare.
#pragma once

#include "euxis/cli/ci_outputs.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace euxis::cli::cmd {

/// The one target, the flags forwarded to the playbook and the CI
/// output flags (--sarif, --sbom, --evidence, --fail-on).
struct ParsedArgs {
    std::string target;
    std::vector<std::string> passthrough;
    CiOutputs outputs;
    bool help{false};  ///< --help or -h, honoured once the rest parses
};

/// Parse args; flags in `mode_flags` are accepted and left to the
/// caller. Unknown flags, a second positional, an output flag without
/// its value and an unknown --fail-on severity are errors (the caller
/// exits 64).
[[nodiscard]] auto parse_common(const std::vector<std::string>& args,
                                const std::vector<std::string>& mode_flags = {})
    -> std::expected<ParsedArgs, std::string>;

/// check's verification mode (the last mode flag wins) and --enrich.
[[nodiscard]] auto check_mode(const std::vector<std::string>& args) -> std::pair<std::string, bool>;

/// Print "euxis <command>: <message>" to stderr; return 64.
auto usage_error(std::string_view command, const std::string& message) -> int;

}  // namespace euxis::cli::cmd
