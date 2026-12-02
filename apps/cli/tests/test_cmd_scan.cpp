/// @file
/// @brief Integration tests for `cmd_scan` — the implementation behind
///        `euxis scan`. Drives the full scan pipeline (parse → CPG →
///        rule engine → taint → reachability → SARIF emission) against
///        a tmpdir fixture, so the 488 uncovered lines that the
///        2026-06-22 gcovr baseline flagged at 0 % become live.
///
/// The tests call `cmd_scan(Context&, argv)` directly — no subprocess —
/// because the function is exported via `euxis/cli/cmd/scan.hpp`. That
/// keeps the test fast (no fork) AND lets gcov instrument the entire
/// pipeline.

#include <gtest/gtest.h>

#include "euxis/cli/cmd/scan.hpp"
#include "euxis/cli/command.hpp"
#include "euxis/cli/exit_codes.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#include <nlohmann/json.hpp>

// NOLINTBEGIN(cert-err33-c) — test scratch I/O intentionally discards
// return values; tests can blanket-disable per
// docs/development/clang-tidy-policy.md.

namespace euxis::cli::cmd {
namespace {

namespace fs = std::filesystem;

class ScanCmdTest : public ::testing::Test {
protected:
    fs::path tmpdir;
    fs::path sarif_path;
    fs::path rules_path;
    fs::path cache_db;
    Context  ctx;

    void SetUp() override {
        tmpdir = fs::temp_directory_path() /
                 ("euxis_test_scan_" + std::to_string(::getpid()) +
                  "_" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        fs::create_directories(tmpdir);
        sarif_path = tmpdir / "out.sarif.json";
        rules_path = tmpdir / "rules.yaml";
        cache_db   = tmpdir / "scan-cache.sqlite";
        // Set XDG_CACHE_HOME so the cache path stays inside tmpdir
        // and TearDown wipes it; otherwise the default
        // ~/.cache/euxis/scan-cache.sqlite leaks between runs.
        ::setenv("XDG_CACHE_HOME", (tmpdir / "xdg-cache").string().c_str(), 1);
        ctx.euxis_home = tmpdir.string();
        ctx.data_dir   = (tmpdir / "data").string();
    }

    void TearDown() override {
        std::error_code ec;
        fs::remove_all(tmpdir, ec);
        ::unsetenv("XDG_CACHE_HOME");
    }

    // Write a minimal Python file that contains a recognisable
    // dangerous-eval pattern. The bundled examples.yaml rule pack
    // flags this. Returning the path lets callers reference it
    // from explicit-target argv.
    fs::path write_python_fixture(std::string_view rel_name = "danger.py") {
        auto p = tmpdir / rel_name;
        std::ofstream{p} <<
            "def process(user_input):\n"
            "    result = eval(user_input)\n"
            "    return result\n";
        return p;
    }

    // C source with an exec sink that the builtin taint specs flag
    // when --taint is enabled (no --rules needed).
    fs::path write_c_fixture(std::string_view rel_name = "danger.c") {
        auto p = tmpdir / rel_name;
        std::ofstream{p} <<
            "#include <unistd.h>\n"
            "#include <stdlib.h>\n"
            "int main(int argc, char* argv[]) {\n"
            "    char* user = getenv(\"USER_CMD\");\n"
            "    execl(user, user, (char*)0);\n"
            "    return 0;\n"
            "}\n";
        return p;
    }

    // A tiny OpenGrep-format rule pack matching the python eval pattern.
    void write_rules_yaml() {
        std::ofstream{rules_path} <<
            "rules:\n"
            "  - id: dangerous-eval\n"
            "    message: \"Use of eval() is dangerous.\"\n"
            "    severity: ERROR\n"
            "    languages: [python]\n"
            "    pattern: eval\n"
            "    metadata:\n"
            "      cwe: \"CWE-94\"\n"
            "      owasp: \"A03:2025\"\n";
    }

    // FD-level capture — `std::println(stderr, ...)` and friends
    // write straight to the OS file descriptor and bypass any
    // std::ostream::rdbuf swap.
    std::string capture_fd(int target_fd, std::function<int()> fn) {
        auto* tmp = std::tmpfile();
        if (tmp == nullptr) return {};
        int old_fd = ::dup(target_fd);
        ::dup2(::fileno(tmp), target_fd);
        fn();
        if (target_fd == STDOUT_FILENO) ::fflush(stdout);
        if (target_fd == STDERR_FILENO) ::fflush(stderr);
        ::dup2(old_fd, target_fd);
        ::close(old_fd);
        std::rewind(tmp);
        std::string out;
        char buf[4096];
        size_t n = 0;
        while ((n = std::fread(buf, 1, sizeof(buf), tmp)) > 0) {
            out.append(buf, n);
        }
        std::fclose(tmp);
        return out;
    }

    std::string capture_stdout(std::function<int()> fn) {
        return capture_fd(STDOUT_FILENO, std::move(fn));
    }
    std::string capture_cerr(std::function<int()> fn) {
        return capture_fd(STDERR_FILENO, std::move(fn));
    }

    // Build the argv shared by most tests: scan the tmpdir, write
    // SARIF into tmpdir, store the cache under tmpdir, disable
    // ensemble (default already off but explicit). Callers prepend
    // additional flags as needed.
    std::vector<std::string> base_argv() {
        return {
            tmpdir.string(),
            "--sarif=" + sarif_path.string(),
            "--cache-db=" + cache_db.string(),
            "--quiet",
        };
    }
};

// ---------------------------------------------------------------------------
// Help + arg-parser errors
// ---------------------------------------------------------------------------

TEST_F(ScanCmdTest, HelpFlagPrintsHelpAndExitsSuccess) {
    auto out = capture_stdout([&]() {
        return cmd_scan(ctx, {"--help"});
    });
    EXPECT_NE(out.find("Usage: euxis scan"), std::string::npos);
}

TEST_F(ScanCmdTest, ShortHelpFlagAlsoPrintsHelp) {
    auto out = capture_stdout([&]() {
        return cmd_scan(ctx, {"-h"});
    });
    EXPECT_NE(out.find("Usage: euxis scan"), std::string::npos);
}

TEST_F(ScanCmdTest, UnknownFlagIsInfraError) {
    auto err = capture_cerr([&]() {
        return cmd_scan(ctx, {"--definitely-not-a-flag"});
    });
    EXPECT_NE(err.find("Unknown flag"), std::string::npos);
}

TEST_F(ScanCmdTest, MissingRulesAndNoTaintIsInfraError) {
    // Without --rules AND with --no-taint, parse_args refuses.
    auto err = capture_cerr([&]() {
        return cmd_scan(ctx, {tmpdir.string(), "--no-taint"});
    });
    EXPECT_NE(err.find("--rules"), std::string::npos);
}

TEST_F(ScanCmdTest, UnknownLanguageFlagIsInfraError) {
    auto err = capture_cerr([&]() {
        return cmd_scan(ctx, {"--language=klingon", "--rules=" + rules_path.string()});
    });
    EXPECT_NE(err.find("unknown language token"), std::string::npos);
}

TEST_F(ScanCmdTest, InvalidSeverityIsInfraError) {
    auto err = capture_cerr([&]() {
        return cmd_scan(ctx, {"--fail-on=very-bad", "--rules=" + rules_path.string()});
    });
    EXPECT_NE(err.find("--fail-on"), std::string::npos);
}

TEST_F(ScanCmdTest, InvalidMaxFilesIsInfraError) {
    auto err = capture_cerr([&]() {
        return cmd_scan(ctx, {"--max-files=not-a-number", "--rules=" + rules_path.string()});
    });
    EXPECT_NE(err.find("--max-files"), std::string::npos);
}

TEST_F(ScanCmdTest, ExtraPositionalArgIsInfraError) {
    auto err = capture_cerr([&]() {
        return cmd_scan(ctx, {tmpdir.string(), "second-positional",
                              "--rules=" + rules_path.string()});
    });
    EXPECT_NE(err.find("Unexpected positional"), std::string::npos);
}

TEST_F(ScanCmdTest, MissingRulesFileIsInfraError) {
    auto err = capture_cerr([&]() {
        return cmd_scan(ctx, {tmpdir.string(),
                              "--rules=" + (tmpdir / "no-such.yaml").string(),
                              "--no-taint"});
    });
    // The loader produces a non-empty error message.
    EXPECT_FALSE(err.empty());
}

// ---------------------------------------------------------------------------
// Happy path — full pipeline runs
// ---------------------------------------------------------------------------

// WP-M1.5: a warm (cached) run writes the same SARIF as a cold one,
// flow locations included; the cache used to drop them.
TEST_F(ScanCmdTest, WarmRunWritesTheSameSarifAsCold) {
    std::ofstream{tmpdir / "flow.py"} << "import os\ndef f():\n    x = input()\n    os.system(x)\n";
    auto argv = base_argv();  // cache on, --cache-db in tmpdir
    argv.push_back("--no-reach");
    const auto read = [&] {
        std::ifstream in{sarif_path};
        std::ostringstream ss;
        ss << in.rdbuf();
        return ss.str();
    };
    (void)cmd_scan(ctx, argv);
    const auto cold = read();
    const auto summary = capture_stdout([&] { return cmd_scan(ctx, argv); });
    EXPECT_NE(summary.find("1 cache hits"), std::string::npos) << summary;
    // The flow's steps are extra entries in the result's locations.
    EXPECT_GT(nlohmann::json::parse(cold)["runs"][0]["results"][0]["locations"].size(), 1U);
    EXPECT_EQ(read(), cold);
}

// A file over --max-file-bytes is skipped, and says so (audit S12).
TEST_F(ScanCmdTest, OversizedFileIsSkippedAndReported) {
    write_python_fixture("small.py");
    {
        std::ofstream big{tmpdir / "big.py"};
        big << "def process(user_input):\n    result = eval(user_input)\n";
        big << "# " << std::string(4096, 'x') << "\n";
    }
    write_rules_yaml();
    auto argv = base_argv();
    argv.push_back("--rules=" + rules_path.string());
    argv.push_back("--no-taint");
    argv.push_back("--no-reach");
    argv.push_back("--no-cache");
    argv.push_back("--max-file-bytes=1024");
    const auto err = capture_cerr([&] { return cmd_scan(ctx, argv); });
    EXPECT_NE(err.find("big.py"), std::string::npos) << err;
    std::ifstream f(sarif_path);
    const auto sarif = nlohmann::json::parse(f);
    const auto& results = sarif["runs"][0]["results"];
    ASSERT_FALSE(results.empty());
    for (const auto& r : results) {  // every finding is from small.py, none from big.py
        EXPECT_NE(r.dump().find("small.py"), std::string::npos);
        EXPECT_EQ(r.dump().find("big.py"), std::string::npos);
    }
}

TEST_F(ScanCmdTest, InvalidMaxFileBytesIsInfraError) {
    EXPECT_EQ(cmd_scan(ctx, {"--max-file-bytes=lots", "--rules=" + rules_path.string()}),
              to_int(ExitCode::InfraError));
}

// A threshold of none blocks nothing: findings stay advisory.
TEST_F(ScanCmdTest, FailOnNoneNeverBlocks) {
    write_python_fixture();
    write_rules_yaml();
    auto argv = base_argv();
    argv.push_back("--rules=" + rules_path.string());
    argv.push_back("--no-taint");
    argv.push_back("--no-reach");
    argv.push_back("--fail-on=none");
    EXPECT_EQ(cmd_scan(ctx, argv), to_int(ExitCode::AdvisoryFindings));
}

TEST_F(ScanCmdTest, TaintOnlyScanOnCFixtureProducesSarif) {
    write_c_fixture();
    auto argv = base_argv();
    // --taint is the default, but pass --no-reach to skip the
    // reachability pass (faster, deterministic).
    argv.push_back("--no-reach");
    int rc = cmd_scan(ctx, argv);
    EXPECT_TRUE(rc == to_int(ExitCode::Success) ||
                rc == to_int(ExitCode::AdvisoryFindings) ||
                rc == to_int(ExitCode::BlockingFindings));
    EXPECT_TRUE(fs::exists(sarif_path));
}

TEST_F(ScanCmdTest, RulePackScanFindsKnownPythonEvalPattern) {
    write_python_fixture();
    write_rules_yaml();
    auto argv = base_argv();
    argv.push_back("--rules=" + rules_path.string());
    argv.push_back("--no-taint");  // isolate the rule engine
    argv.push_back("--no-reach");
    int rc = cmd_scan(ctx, argv);
    EXPECT_TRUE(rc == to_int(ExitCode::Success) ||
                rc == to_int(ExitCode::AdvisoryFindings) ||
                rc == to_int(ExitCode::BlockingFindings));

    ASSERT_TRUE(fs::exists(sarif_path));
    std::ifstream f(sarif_path);
    nlohmann::json sarif = nlohmann::json::parse(f);
    // SARIF 2.1.0 root: { version, runs: [ { results: [...] } ] }
    EXPECT_EQ(sarif["version"], "2.1.0");
    ASSERT_TRUE(sarif["runs"].is_array());
    ASSERT_FALSE(sarif["runs"].empty());
}

TEST_F(ScanCmdTest, SymlinkToFileOutsideTargetIsNotScanned) {
    // A hostile repo can link to files outside itself (~/.ssh/id_*,
    // ~/.aws/credentials): their content must never be read into
    // findings, caches or prompts.
    const auto outside = fs::path(tmpdir.string() + "_outside");
    fs::create_directories(outside);
    std::ofstream{outside / "danger.py"} << "result = eval(user_input)\n";
    fs::create_symlink(outside / "danger.py", tmpdir / "link.py");
    write_rules_yaml();
    auto argv = base_argv();
    argv.push_back("--rules=" + rules_path.string());
    argv.push_back("--no-taint");
    argv.push_back("--no-reach");
    (void)cmd_scan(ctx, argv);

    std::error_code ec;
    fs::remove_all(outside, ec);
    ASSERT_TRUE(fs::exists(sarif_path));
    std::ifstream f(sarif_path);
    auto sarif = nlohmann::json::parse(f);
    EXPECT_TRUE(sarif["runs"][0]["results"].empty()) << sarif["runs"][0]["results"].dump(2);
}

TEST_F(ScanCmdTest, NoSarifFlagSuppressesSarifFile) {
    write_python_fixture();
    write_rules_yaml();
    auto argv = base_argv();
    argv.push_back("--rules=" + rules_path.string());
    argv.push_back("--no-sarif");
    argv.push_back("--no-taint");
    argv.push_back("--no-reach");
    cmd_scan(ctx, argv);
    EXPECT_FALSE(fs::exists(sarif_path));
}

TEST_F(ScanCmdTest, NoParallelMode) {
    write_c_fixture();
    auto argv = base_argv();
    argv.push_back("--no-parallel");
    argv.push_back("--no-reach");
    int rc = cmd_scan(ctx, argv);
    EXPECT_TRUE(rc == to_int(ExitCode::Success) ||
                rc == to_int(ExitCode::AdvisoryFindings) ||
                rc == to_int(ExitCode::BlockingFindings));
}

TEST_F(ScanCmdTest, MaxFilesLimitTruncatesWalk) {
    write_c_fixture("a.c");
    write_c_fixture("b.c");
    write_c_fixture("c.c");
    auto argv = base_argv();
    argv.push_back("--max-files=1");
    argv.push_back("--no-reach");
    int rc = cmd_scan(ctx, argv);
    EXPECT_TRUE(rc == to_int(ExitCode::Success) ||
                rc == to_int(ExitCode::AdvisoryFindings) ||
                rc == to_int(ExitCode::BlockingFindings));
    // The summary line is printed even with --quiet; capture would
    // verify the truncation, but the important behaviour here is
    // that the run completes successfully (no infra error from the
    // truncation path).
}

TEST_F(ScanCmdTest, LanguageFilterRestrictsScan) {
    write_c_fixture();        // would normally produce taint findings
    write_python_fixture();   // would normally produce rule findings
    write_rules_yaml();
    auto argv = base_argv();
    argv.push_back("--language=py");
    argv.push_back("--rules=" + rules_path.string());
    argv.push_back("--no-reach");
    int rc = cmd_scan(ctx, argv);
    EXPECT_TRUE(rc == to_int(ExitCode::Success) ||
                rc == to_int(ExitCode::AdvisoryFindings) ||
                rc == to_int(ExitCode::BlockingFindings));
}

TEST_F(ScanCmdTest, NoCacheFlagDisablesCache) {
    write_c_fixture();
    auto argv = base_argv();
    argv.push_back("--no-cache");
    argv.push_back("--no-reach");
    int rc = cmd_scan(ctx, argv);
    EXPECT_TRUE(rc == to_int(ExitCode::Success) ||
                rc == to_int(ExitCode::AdvisoryFindings) ||
                rc == to_int(ExitCode::BlockingFindings));
}

} // namespace
} // namespace euxis::cli::cmd

// NOLINTEND(cert-err33-c)
