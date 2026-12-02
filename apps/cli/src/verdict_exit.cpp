// SPDX-License-Identifier: AGPL-3.0-only
#include "euxis/cli/verdict_exit.hpp"

#include <algorithm>
#include <array>

namespace euxis::cli {
namespace {

// Best first; the position is the rank.
constexpr std::array kByRank{ExitCode::Success,          ExitCode::AdvisoryFindings,
                             ExitCode::TimeoutPartial,   ExitCode::PolicyViolation,
                             ExitCode::BlockingFindings, ExitCode::InfraError};

auto rank(ExitCode code) -> std::ptrdiff_t {
    const auto* it = std::ranges::find(kByRank, code);
    return it == kByRank.end() ? std::ssize(kByRank) - 1 : it - kByRank.begin();
}

}  // namespace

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

auto combine_exit_codes(ExitCode a, ExitCode b) -> ExitCode {
    return kByRank.at(static_cast<std::size_t>(std::max(rank(a), rank(b))));
}

}  // namespace euxis::cli
