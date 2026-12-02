// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief The CI outputs of `check`, `triage` and `review`: the
///        deterministic scan behind --sarif and --fail-on, the SBOM
///        behind --sbom, and the evidence pack behind --evidence.
#pragma once

#include "euxis/cli/exit_codes.hpp"
#include "euxis/security/finding.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace euxis::cli {

/// The output flags of one invocation. Empty paths are not written.
struct CiOutputs {
    std::string sarif;     ///< --sarif <path>: SARIF 2.1.0 of the scan
    std::string sbom;      ///< --sbom <path>: CycloneDX 1.6 SBOM
    std::string evidence;  ///< --evidence <path>: evidence pack (.tar.gz)
    /// --fail-on <severity>: scan findings at or above it block (3).
    /// Unset means high; none never blocks.
    std::optional<security::Severity> fail_on;

    [[nodiscard]] auto requested() const -> bool {
        return !sarif.empty() || !sbom.empty() || !evidence.empty() || fail_on.has_value();
    }
};

/// What ran, recorded in the evidence pack's metadata.json.
struct RunInfo {
    std::string command;  ///< check, triage or review
    std::string mode;     ///< flash, standard or forensic
    std::string target;   ///< as given; empty is the current directory
};

/// critical, high, medium, low, info or none.
[[nodiscard]] auto parse_fail_on(std::string_view name) -> std::optional<security::Severity>;

/// Produce the requested outputs for `run.target` and fold the scan's
/// result into the verdict's code (combine_exit_codes). Any output
/// that cannot be produced or written is an infrastructure error (1).
/// Progress goes to stderr, so `--ci` keeps stdout to the artifact.
[[nodiscard]] auto produce_ci_outputs(const CiOutputs& outputs, const RunInfo& run,
                                      ExitCode verdict) -> ExitCode;

}  // namespace euxis::cli
