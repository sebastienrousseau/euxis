// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief --run-verifiers never runs a fork's code in CI: detection of
///        pull requests from forks and the canary that must not appear.

#include "euxis/cli/ci_env.hpp"
#include "euxis/cli/claim_verifiers.hpp"

#include <gtest/gtest.h>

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

constexpr const char* kCiVars[] = {"GITHUB_ACTIONS",
                                   "GITHUB_EVENT_NAME",
                                   "GITHUB_EVENT_PATH",
                                   "CI_MERGE_REQUEST_PROJECT_ID",
                                   "CI_MERGE_REQUEST_SOURCE_PROJECT_ID",
                                   "SYSTEM_PULLREQUEST_ISFORK",
                                   "CHANGE_FORK"};

class CiEnv : public ::testing::Test {
   protected:
    fs::path dir;
    fs::path old_cwd;

    void SetUp() override {
        for (const char* name : kCiVars)
            ::unsetenv(name);
        dir = fs::temp_directory_path() /
              ("euxis_ci_env_" + std::to_string(::getpid()) + "_" +
               ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(dir);
        fs::create_directories(dir / "repo");
        old_cwd = fs::current_path();
    }
    void TearDown() override {
        fs::current_path(old_cwd);
        for (const char* name : kCiVars)
            ::unsetenv(name);
        fs::remove_all(dir);
    }

    // A GitHub pull_request event from `head` into `base`.
    void github_pull_request(const std::string& head, const std::string& base) const {
        const auto event = dir / "event.json";
        std::ofstream{event} << R"({"pull_request":{"head":{"repo":{"full_name":")" << head
                             << R"("}},"base":{"repo":{"full_name":")" << base << R"("}}}})";
        ::setenv("GITHUB_ACTIONS", "true", 1);
        ::setenv("GITHUB_EVENT_NAME", "pull_request", 1);
        ::setenv("GITHUB_EVENT_PATH", event.c_str(), 1);
    }

    // A repository whose `make check` writes a canary file.
    auto canary_repo() const -> fs::path {
        std::ofstream{dir / "repo" / "Makefile"} << "check:\n\ttouch " << (dir / "canary").string()
                                                 << "\n";
        fs::current_path(dir / "repo");
        return dir / "canary";
    }
};

TEST_F(CiEnv, NotCiIsNotAFork) {
    EXPECT_FALSE(pull_request_from_fork());
}

TEST_F(CiEnv, GithubForkPullRequest) {
    github_pull_request("someone/euxis", "sebastienrousseau/euxis");
    EXPECT_TRUE(pull_request_from_fork());
}

TEST_F(CiEnv, GithubSameRepositoryPullRequest) {
    github_pull_request("sebastienrousseau/euxis", "sebastienrousseau/euxis");
    EXPECT_FALSE(pull_request_from_fork());
}

TEST_F(CiEnv, GithubPushIsNotAPullRequest) {
    ::setenv("GITHUB_ACTIONS", "true", 1);
    ::setenv("GITHUB_EVENT_NAME", "push", 1);
    EXPECT_FALSE(pull_request_from_fork());
}

// A pull request whose event cannot be read is treated as a fork.
TEST_F(CiEnv, GithubUnreadableEventFailsClosed) {
    ::setenv("GITHUB_ACTIONS", "true", 1);
    ::setenv("GITHUB_EVENT_NAME", "pull_request_target", 1);
    ::setenv("GITHUB_EVENT_PATH", (dir / "missing.json").c_str(), 1);
    EXPECT_TRUE(pull_request_from_fork());
}

TEST_F(CiEnv, GitlabMergeRequestFromAnotherProject) {
    ::setenv("CI_MERGE_REQUEST_PROJECT_ID", "100", 1);
    ::setenv("CI_MERGE_REQUEST_SOURCE_PROJECT_ID", "200", 1);
    EXPECT_TRUE(pull_request_from_fork());
    ::setenv("CI_MERGE_REQUEST_SOURCE_PROJECT_ID", "100", 1);
    EXPECT_FALSE(pull_request_from_fork());
}

TEST_F(CiEnv, AzureAndJenkinsForks) {
    ::setenv("SYSTEM_PULLREQUEST_ISFORK", "True", 1);
    EXPECT_TRUE(pull_request_from_fork());
    ::setenv("SYSTEM_PULLREQUEST_ISFORK", "False", 1);
    EXPECT_FALSE(pull_request_from_fork());
    ::setenv("CHANGE_FORK", "someone", 1);
    EXPECT_TRUE(pull_request_from_fork());
}

// The plan's test: --run-verifiers on a fork's pull request runs nothing.
TEST_F(CiEnv, ForkPullRequestNeverRunsTheRepositorysCode) {
    const auto canary = canary_repo();
    github_pull_request("someone/euxis", "sebastienrousseau/euxis");
    std::ostringstream tui;
    auto cv = claims::run_claim_verification(30, /*enabled=*/true, tui);
    EXPECT_TRUE(cv.results.empty());
    EXPECT_FALSE(fs::exists(canary));
    EXPECT_NE(tui.str().find("fork"), std::string::npos);
}

// Control: the same fixture does run on a same-repository pull request,
// so the test above fails for the right reason.
TEST_F(CiEnv, SameRepositoryPullRequestRunsVerifiers) {
    const auto canary = canary_repo();
    github_pull_request("sebastienrousseau/euxis", "sebastienrousseau/euxis");
    std::ostringstream tui;
    (void)claims::run_claim_verification(30, /*enabled=*/true, tui);
    EXPECT_TRUE(fs::exists(canary));
}

}  // namespace
}  // namespace euxis::cli
