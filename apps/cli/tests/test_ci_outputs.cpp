// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief The CI outputs of `check`, `triage` and `review`: --sarif,
///        --sbom, --evidence and --fail-on (docs/reference/exit-codes.md).

#include "euxis/cli/ci_outputs.hpp"
#include "euxis/cli/cmd/surface.hpp"
#include "euxis/cli/command.hpp"
#include "euxis/cli/evidence_pack.hpp"
#include "euxis/cli/exit_codes.hpp"
#include "euxis/cli/surface_args.hpp"
#include "euxis/cli/verdict_exit.hpp"

#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace euxis::cli {
namespace {

namespace fs = std::filesystem;
using cmd::parse_common;
using security::Severity;

// ---- combining the verdict code with the scan code ----

TEST(CombineExitCodes, WorseCodeWins) {
    EXPECT_EQ(combine_exit_codes(ExitCode::Success, ExitCode::AdvisoryFindings),
              ExitCode::AdvisoryFindings);
    EXPECT_EQ(combine_exit_codes(ExitCode::AdvisoryFindings, ExitCode::BlockingFindings),
              ExitCode::BlockingFindings);
    EXPECT_EQ(combine_exit_codes(ExitCode::TimeoutPartial, ExitCode::AdvisoryFindings),
              ExitCode::TimeoutPartial);
    EXPECT_EQ(combine_exit_codes(ExitCode::Success, ExitCode::Success), ExitCode::Success);
}

// Same order as the verdict mapping: infra, blocking, policy, timeout.
TEST(CombineExitCodes, FollowsTheVerdictOrder) {
    EXPECT_EQ(combine_exit_codes(ExitCode::PolicyViolation, ExitCode::BlockingFindings),
              ExitCode::BlockingFindings);
    EXPECT_EQ(combine_exit_codes(ExitCode::BlockingFindings, ExitCode::InfraError),
              ExitCode::InfraError);
    EXPECT_EQ(combine_exit_codes(ExitCode::TimeoutPartial, ExitCode::PolicyViolation),
              ExitCode::PolicyViolation);
}

// ---- parsing the output flags ----

TEST(CiOutputArgs, OutputFlagsAreParsedNotForwarded) {
    auto parsed = parse_common({".", "--sarif", "a.sarif", "--sbom", "b.json", "--evidence",
                                "c.tar.gz", "--fail-on", "medium", "--ci"});
    ASSERT_TRUE(parsed) << parsed.error();
    EXPECT_EQ(parsed->target, ".");
    EXPECT_EQ(parsed->outputs.sarif, "a.sarif");
    EXPECT_EQ(parsed->outputs.sbom, "b.json");
    EXPECT_EQ(parsed->outputs.evidence, "c.tar.gz");
    EXPECT_EQ(parsed->outputs.fail_on, Severity::Medium);
    EXPECT_EQ(parsed->passthrough, std::vector<std::string>{"--ci"});
    EXPECT_TRUE(parsed->outputs.requested());
}

TEST(CiOutputArgs, NoOutputFlagsRequestNothing) {
    auto parsed = parse_common({"."});
    ASSERT_TRUE(parsed);
    EXPECT_FALSE(parsed->outputs.requested());
}

TEST(CiOutputArgs, NoneIsAThreshold) {
    auto parsed = parse_common({"--fail-on", "none"});
    ASSERT_TRUE(parsed) << parsed.error();
    EXPECT_EQ(parsed->outputs.fail_on, Severity::None);
}

class CiOutputArgErrors : public ::testing::TestWithParam<std::vector<std::string>> {};

TEST_P(CiOutputArgErrors, AreUsageErrors) {
    EXPECT_FALSE(parse_common(GetParam()));
}

INSTANTIATE_TEST_SUITE_P(MissingOrBadValues, CiOutputArgErrors,
                         ::testing::Values(std::vector<std::string>{"--sarif"},
                                           std::vector<std::string>{"--sbom"},
                                           std::vector<std::string>{"--evidence", "--ci"},
                                           std::vector<std::string>{"--fail-on"},
                                           std::vector<std::string>{"--fail-on", "severe"},
                                           // Removed in 0.0.20: never implemented.
                                           std::vector<std::string>{"--fix"},
                                           std::vector<std::string>{"--json"},
                                           std::vector<std::string>{"--format", "sarif"}));

// compare runs no scan, so it rejects the output flags.
TEST(CiOutputArgs, CompareRejectsThem) {
    Context ctx;
    EXPECT_EQ(cmd::cmd_compare(ctx, {".", "--sarif", "out.sarif"}), to_int(ExitCode::Usage));
}

// ---- the evidence tarball ----

class TempDir : public ::testing::Test {
   protected:
    fs::path dir;
    void SetUp() override {
        dir = fs::temp_directory_path() /
              ("euxis_ci_outputs_" + std::to_string(::getpid()) + "_" +
               ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(dir);
        fs::create_directories(dir / "src");
        ::setenv("XDG_CACHE_HOME", (dir / "cache").c_str(), 1);
    }
    void TearDown() override {
        fs::remove_all(dir);
        ::unsetenv("XDG_CACHE_HOME");
    }
    static auto slurp(const fs::path& p) -> std::string {
        std::ifstream in{p, std::ios::binary};
        std::ostringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }
    // Tainted input reaching os.system: one HIGH finding.
    void write_high_finding() const {
        std::ofstream{dir / "src" / "a.py"} << "import os\ndef f():\n    x = input('> ')\n"
                                               "    os.system(x)\n";
    }
};

using EvidencePack = TempDir;

TEST_F(EvidencePack, IsDeterministic) {
    const std::vector<PackFile> files{{"a.txt", "alpha\n"}, {"b.json", "{}\n"}};
    EXPECT_EQ(tar_gz(files), tar_gz(files));
}

TEST_F(EvidencePack, ExtractsWithSystemTar) {
    if (std::system("tar --version > /dev/null 2>&1") != 0)
        GTEST_SKIP() << "no tar on PATH";
    std::string big(70'000, 'x');  // spans two stored deflate blocks
    const std::vector<PackFile> files{{"findings.sarif", "{\"v\":1}\n"}, {"big.txt", big}};
    std::ofstream{dir / "p.tar.gz", std::ios::binary} << tar_gz(files);
    fs::create_directories(dir / "out");
    const auto cmd =
        "tar -xzf '" + (dir / "p.tar.gz").string() + "' -C '" + (dir / "out").string() + "'";
    ASSERT_EQ(std::system(cmd.c_str()), 0);
    EXPECT_EQ(slurp(dir / "out" / "findings.sarif"), "{\"v\":1}\n");
    EXPECT_EQ(slurp(dir / "out" / "big.txt"), big);
}

// ---- producing the outputs ----

using CiOutputsRun = TempDir;

auto run_info(const fs::path& target) -> RunInfo {
    return RunInfo{.command = "check", .mode = "standard", .target = target.string()};
}

TEST_F(CiOutputsRun, SarifHoldsTheScanFindings) {
    write_high_finding();
    CiOutputs out;
    out.sarif = (dir / "r.sarif").string();
    EXPECT_EQ(produce_ci_outputs(out, run_info(dir / "src"), ExitCode::Success),
              ExitCode::BlockingFindings);  // default threshold: high
    const auto sarif = nlohmann::json::parse(slurp(dir / "r.sarif"));
    EXPECT_EQ(sarif["version"], "2.1.0");
    EXPECT_EQ(sarif["runs"][0]["results"].size(), 1U);
}

TEST_F(CiOutputsRun, FindingsBelowTheThresholdAreAdvisory) {
    write_high_finding();
    CiOutputs out;
    out.fail_on = Severity::Critical;
    EXPECT_EQ(produce_ci_outputs(out, run_info(dir / "src"), ExitCode::Success),
              ExitCode::AdvisoryFindings);
}

TEST_F(CiOutputsRun, FailOnNoneNeverBlocks) {
    write_high_finding();
    CiOutputs out;
    out.fail_on = Severity::None;
    EXPECT_EQ(produce_ci_outputs(out, run_info(dir / "src"), ExitCode::Success),
              ExitCode::AdvisoryFindings);
}

TEST_F(CiOutputsRun, CleanScanKeepsTheVerdictCode) {
    std::ofstream{dir / "src" / "ok.py"} << "print(1)\n";
    CiOutputs out;
    out.fail_on = Severity::Low;
    EXPECT_EQ(produce_ci_outputs(out, run_info(dir / "src"), ExitCode::Success), ExitCode::Success);
    EXPECT_EQ(produce_ci_outputs(out, run_info(dir / "src"), ExitCode::PolicyViolation),
              ExitCode::PolicyViolation);
}

TEST_F(CiOutputsRun, SbomIsCycloneDx) {
    std::ofstream{dir / "src" / "requirements.txt"} << "requests==2.31.0\n";
    CiOutputs out;
    out.sbom = (dir / "s.cdx.json").string();
    EXPECT_EQ(produce_ci_outputs(out, run_info(dir / "src"), ExitCode::Success), ExitCode::Success);
    EXPECT_EQ(nlohmann::json::parse(slurp(dir / "s.cdx.json"))["bomFormat"], "CycloneDX");
}

TEST_F(CiOutputsRun, EvidencePackHoldsSarifSbomAndMetadata) {
    if (std::system("tar --version > /dev/null 2>&1") != 0)
        GTEST_SKIP() << "no tar on PATH";
    write_high_finding();
    CiOutputs out;
    out.evidence = (dir / "e.tar.gz").string();
    EXPECT_EQ(produce_ci_outputs(out, run_info(dir / "src"), ExitCode::AdvisoryFindings),
              ExitCode::BlockingFindings);
    fs::create_directories(dir / "x");
    const auto cmd = "tar -xzf '" + out.evidence + "' -C '" + (dir / "x").string() + "'";
    ASSERT_EQ(std::system(cmd.c_str()), 0);
    EXPECT_EQ(nlohmann::json::parse(slurp(dir / "x" / "findings.sarif"))["version"], "2.1.0");
    EXPECT_EQ(nlohmann::json::parse(slurp(dir / "x" / "sbom.cdx.json"))["bomFormat"], "CycloneDX");
    const auto meta = nlohmann::json::parse(slurp(dir / "x" / "metadata.json"));
    EXPECT_EQ(meta["command"], "check");
    EXPECT_EQ(meta["fail_on"], "high");
    EXPECT_EQ(meta["verdict_exit_code"], 2);
    EXPECT_EQ(meta["exit_code"], 3);
    EXPECT_EQ(meta["findings"], 1);
}

TEST_F(CiOutputsRun, UnwritableOutputIsInfraError) {
    std::ofstream{dir / "src" / "ok.py"} << "print(1)\n";
    CiOutputs out;
    out.sarif = (dir / "missing-dir" / "r.sarif").string();
    EXPECT_EQ(produce_ci_outputs(out, run_info(dir / "src"), ExitCode::Success),
              ExitCode::InfraError);
}

}  // namespace
}  // namespace euxis::cli
