// SPDX-License-Identifier: AGPL-3.0-only
#include "euxis/cli/verdict_exit.hpp"

namespace euxis::cli {

auto verdict_exit_code(const VerdictOutcome& outcome) -> ExitCode {
    if (!outcome.has_evidence)
        return ExitCode::InfraError;
    if (outcome.effective_fails > 0 || outcome.verdict == "BLOCKED")
        return ExitCode::BlockingFindings;
    if (outcome.policy_violated)
        return ExitCode::PolicyViolation;
    const bool trusted = outcome.verdict == "TRUSTED" || outcome.verdict == "TRUSTED WITH GAPS";
    if (trusted)
        return ExitCode::Success;
    if (outcome.timeout_count > 0)
        return ExitCode::TimeoutPartial;
    return ExitCode::AdvisoryFindings;
}

}  // namespace euxis::cli
