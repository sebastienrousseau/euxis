/// @file
/// @brief `euxis scan` — apply OpenGrep-format YAML rule packs to a
///        target directory and emit findings as SARIF.
#pragma once

#include "euxis/cli/command.hpp"
#include "euxis/security/finding.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace euxis::cli::cmd {

/// `euxis scan [target]
///              --rules=<path>
///              [--sarif=<path>] [--no-sarif]
///              [--language=<lang>]
///              [--fail-on=<sev>]
///              [--max-files=<n>] [--max-file-bytes=<n>]
///              [--quiet]`
///
/// Walks `target` (default: cwd), parses every supported file via
/// libs/parse, projects each AST to a CPG via libs/cpg::build, then
/// applies the rule pack(s) from --rules via libs/scan.
///
/// Output: SARIF 2.1.0 with CWE/OWASP taxa to `--sarif=<path>`
/// (default `euxis-scan.sarif.json`). A summary line is printed
/// unless --quiet.
///
/// Exit codes (per docs/reference/exit-codes.md):
///   0  no findings at or above --fail-on
///   1  infra error (rules unreadable, scan target missing, ...)
///   2  advisory findings (below --fail-on, default Medium)
///   3  blocking findings (at or above --fail-on, default High)
int cmd_scan(Context& ctx, const std::vector<std::string>& args);

/// Print `euxis scan --help`.
void print_scan_help();

/// The result of the scan behind `check --sarif/--fail-on/--evidence`.
struct GateScan {
    nlohmann::json sarif;     ///< SARIF 2.1.0 of every finding
    std::size_t findings{0};  ///< all findings
    std::size_t blocking{0};  ///< findings at or above the threshold
};

/// `euxis scan <target>` with its defaults (taint and reachability on,
/// built-in taint specs, no rule packs) but without the cache, which
/// drops each finding's flow locations, so equal trees give equal
/// SARIF. Prints nothing but errors. A threshold of none blocks nothing.
[[nodiscard]] auto run_gate_scan(const std::filesystem::path& target,
                                 euxis::security::Severity fail_on)
    -> std::expected<GateScan, std::string>;

} // namespace euxis::cli::cmd
