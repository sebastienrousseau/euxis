// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief The CI exit-code contract of `check`, `triage` and `review`
///        (docs/reference/exit-codes.md): one test per row of the
///        verdict matrix, plus usage errors on the command surface.

#include "euxis/cli/cmd/surface.hpp"
#include "euxis/cli/command.hpp"
#include "euxis/cli/exit_codes.hpp"
#include "euxis/cli/verdict_exit.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace euxis::cli {
namespace {

auto outcome(std::string verdict, int fails = 0, int timeouts = 0, bool evidence = true,
             bool policy = false) -> VerdictOutcome {
    return VerdictOutcome{.has_evidence = evidence,
                          .verdict = std::move(verdict),
                          .effective_fails = fails,
                          .timeout_count = timeouts,
                          .policy_violated = policy};
}

TEST(ExitContract, TrustedIsSuccess) {
    EXPECT_EQ(verdict_exit_code(outcome("TRUSTED")), ExitCode::Success);
}

TEST(ExitContract, TrustedWithGapsIsSuccess) {
    EXPECT_EQ(verdict_exit_code(outcome("TRUSTED WITH GAPS", 0, 1)), ExitCode::Success);
}

TEST(ExitContract, CautionIsAdvisory) {
    EXPECT_EQ(verdict_exit_code(outcome("CAUTION")), ExitCode::AdvisoryFindings);
}

TEST(ExitContract, BlockedIsBlocking) {
    EXPECT_EQ(verdict_exit_code(outcome("BLOCKED", 2)), ExitCode::BlockingFindings);
}

// Contradictory evidence (some agents pass, some fail) is INCONCLUSIVE;
// a failing agent still blocks.
TEST(ExitContract, ContradictionIsBlocking) {
    EXPECT_EQ(verdict_exit_code(outcome("INCONCLUSIVE", 1)), ExitCode::BlockingFindings);
}

TEST(ExitContract, PolicyViolationOnPassingVerdict) {
    EXPECT_EQ(verdict_exit_code(outcome("TRUSTED", 0, 0, true, true)), ExitCode::PolicyViolation);
}

// A failing verdict is the stronger signal: blocking wins over policy.
TEST(ExitContract, BlockingWinsOverPolicy) {
    EXPECT_EQ(verdict_exit_code(outcome("BLOCKED", 1, 0, true, true)), ExitCode::BlockingFindings);
}

TEST(ExitContract, TimeoutWithoutTrustIsTimeoutPartial) {
    EXPECT_EQ(verdict_exit_code(outcome("CAUTION", 0, 2)), ExitCode::TimeoutPartial);
}

TEST(ExitContract, NoEvidenceIsInfraError) {
    EXPECT_EQ(verdict_exit_code(outcome("", 0, 0, false)), ExitCode::InfraError);
}

TEST(ExitContract, UsageIsSixtyFour) {
    EXPECT_EQ(to_int(ExitCode::Usage), 64);
}

// ---- usage errors on the command surface (no agent runs) ----

using SurfaceFn = int (*)(Context&, const std::vector<std::string>&);

class SurfaceUsage : public ::testing::TestWithParam<SurfaceFn> {};

TEST_P(SurfaceUsage, UnknownFlagIsUsageError) {
    Context ctx;
    EXPECT_EQ(GetParam()(ctx, {"--definitely-not-a-flag"}), to_int(ExitCode::Usage));
}

TEST_P(SurfaceUsage, SecondPositionalIsUsageError) {
    Context ctx;
    EXPECT_EQ(GetParam()(ctx, {"a", "b"}), to_int(ExitCode::Usage));
}

TEST_P(SurfaceUsage, FormatWithoutValueIsUsageError) {
    Context ctx;
    EXPECT_EQ(GetParam()(ctx, {"--format"}), to_int(ExitCode::Usage));
}

// --help is honoured only after the arguments parse, so a documented
// line plus --help checks every flag without running anything.
TEST_P(SurfaceUsage, UnknownFlagBeforeHelpIsUsageError) {
    Context ctx;
    EXPECT_EQ(GetParam()(ctx, {"--definitely-not-a-flag", "--help"}), to_int(ExitCode::Usage));
}

TEST_P(SurfaceUsage, ValidFlagsThenHelpPrintsHelp) {
    Context ctx;
    EXPECT_EQ(GetParam()(ctx, {".", "--ci", "--fail-on", "high", "--help"}), 0);
}

INSTANTIATE_TEST_SUITE_P(CheckTriageReview, SurfaceUsage,
                         ::testing::Values(&cmd::cmd_check, &cmd::cmd_triage, &cmd::cmd_review));

}  // namespace
}  // namespace euxis::cli
