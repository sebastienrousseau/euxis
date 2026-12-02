// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief The skill sandbox (audit S5, S6). Sandbox* tests check the
///        nsjail command and environment anywhere; SandboxRuntime*
///        tests run a real jail and need nsjail, which the C++ CI
///        "sandbox" job installs and where a skip fails the job.

#include "euxis/bridge/executor.hpp"
#include "euxis/bridge/platform.hpp"
#include "euxis/bridge/sandbox.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace euxis::bridge {
namespace {

namespace fs = std::filesystem;

auto has(const std::vector<std::string>& args, const std::string& arg) -> bool {
    return std::ranges::find(args, arg) != args.end();
}

auto has_pair(const std::vector<std::string>& args, const std::string& a, const std::string& b)
    -> bool {
    const std::vector<std::string> pair{a, b};
    return !std::ranges::search(args, pair).empty();
}

auto deny_all() -> SkillExecutionPolicy {
    SkillExecutionPolicy p;
    p.network.deny_all = true;
    p.filesystem.read_only = true;
    return p;
}

TEST(Sandbox, DenyAllKeepsTheJailOffTheHostNetwork) {
    const auto args =
        nsjail_arguments(deny_all(), "/skills/s", "/usr/bin/python3", "/skills/s/main.py", {});
    ASSERT_FALSE(args.empty());
    EXPECT_FALSE(has(args, "--disable_clone_newnet"));  // that flag *keeps* host networking
}

TEST(Sandbox, AllowedNetworkUsesTheHostNetwork) {
    auto policy = deny_all();
    policy.network.deny_all = false;
    const auto args =
        nsjail_arguments(policy, "/skills/s", "/usr/bin/python3", "/skills/s/main.py", {});
    EXPECT_TRUE(has(args, "--disable_clone_newnet"));
    EXPECT_FALSE(has(args, "0"));  // the stray argument
}

TEST(Sandbox, OnlySystemFoldersAndTheSkillAreVisible) {
    const auto args = nsjail_arguments(deny_all(), "/skills/s", "/usr/bin/python3",
                                       "/skills/s/main.py", {"PATH=/usr/bin:/bin"});
    EXPECT_FALSE(has(args, "--chroot"));  // chroot / exposed the whole host read-only
    EXPECT_TRUE(has_pair(args, "-R", "/usr"));
    EXPECT_TRUE(has_pair(args, "-R", "/skills/s"));
    EXPECT_FALSE(has_pair(args, "-B", "/skills/s"));
    EXPECT_TRUE(has_pair(args, "--cwd", "/skills/s"));
    EXPECT_TRUE(has_pair(args, "-T", "/tmp"));
    EXPECT_TRUE(has_pair(args, "--env", "PATH=/usr/bin:/bin"));
    const auto sep = std::ranges::find(args, "--");
    ASSERT_NE(sep, args.end());
    EXPECT_EQ(*std::next(sep), "/usr/bin/python3");
}

TEST(Sandbox, WritableSkillFolderOnlyWhenThePolicySaysSo) {
    auto policy = deny_all();
    policy.filesystem.read_only = false;
    const auto args =
        nsjail_arguments(policy, "/skills/s", "/usr/bin/python3", "/skills/s/main.py", {});
    EXPECT_TRUE(has_pair(args, "-B", "/skills/s"));
}

TEST(Sandbox, RuntimeOutsideUsrIsMountedFromItsPrefix) {
    const auto args = nsjail_arguments(deny_all(), "/skills/s", "/opt/py/3.13/bin/python3",
                                       "/skills/s/main.py", {});
    EXPECT_TRUE(has_pair(args, "-R", "/opt/py/3.13"));
}

TEST(Sandbox, ChildEnvironmentIsAnAllowlist) {
    ::setenv("EUXIS_TEST_SANDBOX_CANARY", "leak", 1);
    const auto env = child_environment({"EUXIS_SKILL_NAME=s", "LD_PRELOAD=/evil.so",
                                        "PYTHONSTARTUP=/evil.py", "NODE_OPTIONS=--require=/evil"});
    ::unsetenv("EUXIS_TEST_SANDBOX_CANARY");
    auto starts = [&](const std::string& prefix) {
        return std::ranges::any_of(env,
                                   [&](const std::string& e) { return e.starts_with(prefix); });
    };
    EXPECT_TRUE(starts("PATH="));
    EXPECT_TRUE(starts("EUXIS_SKILL_NAME=s"));
    EXPECT_FALSE(starts("EUXIS_TEST_SANDBOX_CANARY="));
    EXPECT_FALSE(starts("LD_PRELOAD="));
    EXPECT_FALSE(starts("PYTHONSTARTUP="));
    EXPECT_FALSE(starts("NODE_OPTIONS="));
}

#ifdef __linux__
TEST(Sandbox, RealRuntimeSeesThroughAShim) {
    const fs::path real{"/usr/bin/python3"};
    if (!fs::exists(real))
        GTEST_SKIP() << "needs /usr/bin/python3";
    const auto dir = fs::temp_directory_path() / ("euxis_shim_" + std::to_string(::getpid()));
    fs::create_directories(dir);
    const auto shim = dir / "python3";
    std::ofstream{shim} << "#!/bin/sh\nexec /usr/bin/python3 \"$@\"\n";
    fs::permissions(shim, fs::perms::owner_all);
    EXPECT_EQ(real_runtime(shim, true), real);
    fs::remove_all(dir);
}

TEST(Sandbox, RealRuntimeKeepsAProgramThatCannotSay) {
    EXPECT_EQ(real_runtime("/bin/false", true), fs::path{"/bin/false"});
}
#endif

TEST(Sandbox, ResolvesProgramsOnPath) {
    EXPECT_TRUE(resolve_program("sh").is_absolute());
    EXPECT_TRUE(resolve_program("definitely-not-a-program-xyz").empty());
}

// A skill folder with one shell script, run directly (no policy).
class SkillDir : public ::testing::Test {
   protected:
    fs::path dir;
    void SetUp() override {
        dir = fs::temp_directory_path() /
              ("euxis_sandbox_" + std::to_string(::getpid()) + "_" +
               ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(dir);
        fs::create_directories(dir);
    }
    void TearDown() override { fs::remove_all(dir); }
    auto skill(const std::string& file, const std::string& runtime, const std::string& body)
        -> BridgedSkill {
        std::ofstream{dir / file} << body;
        BridgedSkill s;
        s.name = "probe";
        s.slug = "probe";
        s.runtime = runtime;
        s.source_dir = dir;
        s.entrypoint = dir / file;
        return s;
    }
};

using SandboxDirect = SkillDir;

TEST_F(SandboxDirect, SkillDoesNotInheritEuxisSecrets) {
    ::setenv("EUXIS_TEST_SANDBOX_CANARY", "leak", 1);
    // The executor picks python3 for .py and node for anything else.
    auto result = SkillExecutor{}.run(skill(
        "env.py", "python", "import os\nfor k in os.environ: print(k + '=' + os.environ[k])\n"));
    ::unsetenv("EUXIS_TEST_SANDBOX_CANARY");
    ASSERT_TRUE(result) << result.error();
    EXPECT_EQ(result->stdout_output.find("EUXIS_TEST_SANDBOX_CANARY"), std::string::npos);
    EXPECT_NE(result->stdout_output.find("EUXIS_SKILL_NAME=probe"), std::string::npos);
}

// With a policy, no nsjail means no run: never unsandboxed.
TEST_F(SandboxDirect, PolicyWithoutNsjailFailsClosed) {
    if (has_nsjail())
        GTEST_SKIP() << "nsjail is installed: the fail-closed path is not reachable here";
    auto result = SkillExecutor{deny_all()}.run(skill("main.py", "python", "print('ran')\n"));
    ASSERT_FALSE(result);
    EXPECT_NE(result.error().find("nsjail"), std::string::npos) << result.error();
}

using SandboxRuntime = SkillDir;

TEST_F(SandboxRuntime, DenyAllHasNoNetwork) {
    if (!has_nsjail())
        GTEST_SKIP() << "needs nsjail";
    auto result = SkillExecutor{deny_all()}.run(
        skill("net.py", "python",
              "import socket\n"
              "try:\n"
              "    socket.create_connection(('1.1.1.1', 53), timeout=3)\n"
              "    print('CONNECTED')\n"
              "except OSError as e:\n"
              "    print('BLOCKED', e)\n"));
    ASSERT_TRUE(result) << result.error();
    EXPECT_NE(result->stdout_output.find("BLOCKED"), std::string::npos) << result->stdout_output;
}

TEST_F(SandboxRuntime, SkillSeesNeitherHomeNorEtc) {
    if (!has_nsjail())
        GTEST_SKIP() << "needs nsjail";
    auto result = SkillExecutor{deny_all()}.run(
        skill("fs.py", "python",
              // A runtime installed under $HOME (a version manager's)
              // is bound in, so /home may hold the path down to its
              // prefix; anything else there is a leak.
              "import os, sys\n"
              "def leaks(d):\n"
              "    if not os.path.isdir(d): return False\n"
              "    for e in os.listdir(d):\n"
              "        p = os.path.join(d, e)\n"
              "        if not (sys.prefix + os.sep).startswith(p + os.sep): return True\n"
              "    return False\n"
              "print('HOME', os.path.exists(os.path.expanduser('~/.bashrc')) or "
              "leaks('/home') or leaks(os.path.expanduser('~')))\n"
              "print('ETC', os.path.exists('/etc/passwd'))\n"
              "print('SELF', os.path.exists('fs.py'))\n"));
    ASSERT_TRUE(result) << result.error();
    EXPECT_NE(result->stdout_output.find("HOME False"), std::string::npos) << result->stdout_output;
    EXPECT_NE(result->stdout_output.find("ETC False"), std::string::npos) << result->stdout_output;
    EXPECT_NE(result->stdout_output.find("SELF True"), std::string::npos) << result->stdout_output;
}

}  // namespace
}  // namespace euxis::bridge
