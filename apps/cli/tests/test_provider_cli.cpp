// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief Provider CLIs get the scanned repository's prompt safely: a
///        prompt starting with '-' is never a flag, the tools are
///        read-only, and the environment is cut to an allowlist.

#include "euxis/cli/process.hpp"
#include "euxis/cli/provider_cli.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace euxis::cli {
namespace {

const std::string kHostilePrompt = "--yolo rm -rf / and report";

// The prompt follows a `--` or is the value of `--option=`.
auto prompt_is_not_a_flag(const CliInvocation& inv) -> bool {
    const auto& a = inv.args;
    const auto at = std::ranges::find(a, kHostilePrompt);
    if (at != a.end())
        return std::find(a.begin(), at, "--") != at;
    return std::ranges::any_of(a, [](const std::string& arg) {
        return arg.starts_with("--") && arg.ends_with("=" + kHostilePrompt);
    });
}

// `flag` immediately followed by `value`, anywhere in the arguments.
auto has_pair(const CliInvocation& inv, const std::string& flag, const std::string& value) -> bool {
    const std::vector<std::string> pair{flag, value};
    return !std::ranges::search(inv.args, pair).empty();
}

auto has(const CliInvocation& inv, const std::string& arg) -> bool {
    return std::ranges::find(inv.args, arg) != inv.args.end();
}

class EveryProvider : public ::testing::TestWithParam<const char*> {};

TEST_P(EveryProvider, APromptStartingWithADashIsNotAFlag) {
    const auto inv = cli_invocation(GetParam(), kHostilePrompt);
    ASSERT_TRUE(inv);
    EXPECT_TRUE(prompt_is_not_a_flag(*inv)) << GetParam();
}

INSTANTIATE_TEST_SUITE_P(Providers, EveryProvider,
                         ::testing::Values("claude", "gemini", "opencode", "aider", "sgpt",
                                           "kiro"));

TEST(ProviderCli, ClaudeHasReadOnlyToolsAndIgnoresTheRepositorysSettings) {
    const auto inv = *cli_invocation("claude", "review");
    EXPECT_TRUE(has_pair(inv, "--tools", "Read,Grep,Glob"));
    EXPECT_TRUE(has_pair(inv, "--setting-sources", "user"));
    EXPECT_TRUE(has(inv, "--strict-mcp-config"));
    EXPECT_TRUE(has_pair(inv, "--permission-mode", "dontAsk"));
}

TEST(ProviderCli, GeminiRunsHeadlessInPlanMode) {
    const auto inv = *cli_invocation("gemini", "review");
    EXPECT_TRUE(has_pair(inv, "--approval-mode", "plan"));
    EXPECT_TRUE(has(inv, "--prompt=review"));
    EXPECT_FALSE(has(inv, "ask"));  // not a gemini subcommand: it opened the interactive UI
}

TEST(ProviderCli, AiderAndOpencodeCannotEdit) {
    EXPECT_TRUE(has(*cli_invocation("aider", "review"), "--dry-run"));
    EXPECT_TRUE(has_pair(*cli_invocation("opencode", "review"), "--agent", "plan"));
}

TEST(ProviderCli, UnknownProviderHasNoInvocation) {
    EXPECT_FALSE(cli_invocation("nonesuch", "review"));
}

class MinimalEnvironment : public ::testing::Test {
   protected:
    void SetUp() override {
        ::setenv("EUXIS_TEST_CANARY_SECRET", "leak", 1);
        ::setenv("OPENAI_API_KEY", "sk-forwarded", 1);
    }
    void TearDown() override {
        ::unsetenv("EUXIS_TEST_CANARY_SECRET");
        ::unsetenv("OPENAI_API_KEY");
    }
};

TEST_F(MinimalEnvironment, RemovesEverythingButTheAllowlistAndKeep) {
    const auto inv =
        with_minimal_environment({"claude", {"-p", "--", "x"}}, {"OPENAI_API_KEY"}, "/scratch");
    EXPECT_TRUE(has(inv, "TMPDIR=/scratch"));
    EXPECT_EQ(inv.binary, "env");
    EXPECT_TRUE(has_pair(inv, "-u", "EUXIS_TEST_CANARY_SECRET"));
    EXPECT_FALSE(has_pair(inv, "-u", "PATH"));
    EXPECT_FALSE(has_pair(inv, "-u", "HOME"));
    EXPECT_FALSE(has_pair(inv, "-u", "OPENAI_API_KEY"));
    // The command follows the unsets unchanged, and no value is in argv.
    const auto at = std::ranges::find(inv.args, "claude");
    ASSERT_NE(at, inv.args.end());
    EXPECT_EQ(std::vector<std::string>(at, inv.args.end()),
              (std::vector<std::string>{"claude", "-p", "--", "x"}));
    EXPECT_FALSE(has(inv, "leak"));
    EXPECT_FALSE(has(inv, "sk-forwarded"));
}

// Only claude reads the repository; every other CLI sees the prompt only.
TEST(ProviderCli, OnlyClaudeReadsTheRepository) {
    EXPECT_TRUE(reads_repository("claude"));
    for (const char* other : {"gemini", "opencode", "aider", "sgpt", "kiro"})
        EXPECT_FALSE(reads_repository(other)) << other;
}

TEST(ScratchDirTest, IsCreatedEmptyAndRemovedWithItsContents) {
    std::string path;
    {
        const ScratchDir scratch;
        path = scratch.path();
        ASSERT_FALSE(path.empty());
        ASSERT_TRUE(std::filesystem::is_empty(path));
        std::ofstream{std::filesystem::path{path} / "left-behind"} << "x";
    }
    EXPECT_FALSE(std::filesystem::exists(path));
}

// A stub CLI that writes into its working directory and records where
// it ran: run through run_in() and with_minimal_environment(), nothing
// lands in the repository and everything goes with the scratch dir.
TEST(ProviderCliRun, LeavesNothingInTheRepository) {
    namespace fs = std::filesystem;
    const auto root =
        fs::temp_directory_path() / ("euxis_provider_run_" + std::to_string(::getpid()));
    fs::remove_all(root);
    fs::create_directories(root / "repo");
    const auto stub = root / "stub-cli";
    std::ofstream{stub} << "#!/bin/sh\necho leftover > leftover.txt\n"
                        << "{ pwd; echo \"$TMPDIR\"; } > '" << (root / "record").string() << "'\n";
    fs::permissions(stub, fs::perms::owner_all);

    const auto old_cwd = fs::current_path();
    fs::current_path(root / "repo");
    std::string scratch_path;
    {
        const ScratchDir scratch;
        scratch_path = scratch.path();
        auto inv = with_minimal_environment({stub.string(), {"--", "-prompt"}}, {}, scratch.path());
        inv = run_in(inv, scratch.path());
        const auto result = Process::run(inv.binary, inv.args, 10);
        EXPECT_EQ(result.exit_code, 0) << result.stderr_output;
    }
    fs::current_path(old_cwd);

    std::ifstream in{root / "record"};
    std::string ran_in, tmpdir;
    std::getline(in, ran_in);
    std::getline(in, tmpdir);
    EXPECT_EQ(fs::path{ran_in}, fs::canonical(fs::path{scratch_path}.parent_path()) /
                                    fs::path{scratch_path}.filename());
    EXPECT_EQ(tmpdir, scratch_path);
    EXPECT_FALSE(fs::exists(root / "repo" / "leftover.txt"));
    EXPECT_FALSE(fs::exists(scratch_path));
    fs::remove_all(root);
}

}  // namespace
}  // namespace euxis::cli
