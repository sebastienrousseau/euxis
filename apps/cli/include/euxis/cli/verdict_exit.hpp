// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief Map a playbook verdict to the documented CI exit code
///        (docs/reference/exit-codes.md).
#pragma once

#include "euxis/cli/exit_codes.hpp"

#include <string>

namespace euxis::cli {

/// What the playbook knows when it decides how the process exits.
struct VerdictOutcome {
    /// At least one agent or built-in check produced evidence.
    bool has_evidence{false};
    /// TRUSTED, TRUSTED WITH GAPS, CAUTION, BLOCKED or INCONCLUSIVE.
    std::string verdict;
    /// Failing evidence after decisive negatives and built-in checks.
    int effective_fails{0};
    /// Agents that ran out of time.
    int timeout_count{0};
    /// An active policy reported at least one violation.
    bool policy_violated{false};
};

/// In order: no evidence is an infrastructure error (1); any failing
/// evidence blocks (3); a policy violation is 4; a verdict short of
/// trusted with timed-out agents is a partial result (5); CAUTION or
/// INCONCLUSIVE is advisory (2); TRUSTED and TRUSTED WITH GAPS pass (0).
[[nodiscard]] auto verdict_exit_code(const VerdictOutcome& outcome) -> ExitCode;

}  // namespace euxis::cli
