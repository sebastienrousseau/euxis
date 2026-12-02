// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief The version the CLI reports is the release version, from
///        project(VERSION) (WP-M1.5).

#include "euxis/cli/cmd/scan.hpp"
#include "euxis/cli/command.hpp"
#include "euxis/cli/sarif.hpp"
#include "euxis/version.hpp"

#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace euxis::cli {
namespace {

namespace fs = std::filesystem;

TEST(Version, SarifToolVersionIsTheRelease) {
    const auto sarif = findings_to_sarif(std::vector<euxis::security::Finding>{});
    EXPECT_EQ(sarif["runs"][0]["tool"]["driver"]["version"], std::string{euxis::kVersion});
}

TEST(Version, ScanSarifCarriesTheRelease) {
    const auto dir = fs::temp_directory_path() / ("euxis_version_" + std::to_string(::getpid()));
    fs::create_directories(dir);
    std::ofstream{dir / "a.py"} << "print(1)\n";
    ::setenv("XDG_CACHE_HOME", (dir / "cache").c_str(), 1);
    Context ctx;
    (void)cmd::cmd_scan(ctx, {dir.string(), "--sarif=" + (dir / "r.sarif").string(), "--quiet"});
    ::unsetenv("XDG_CACHE_HOME");
    std::ifstream in{dir / "r.sarif"};
    const auto sarif = nlohmann::json::parse(in);
    EXPECT_EQ(sarif["runs"][0]["tool"]["driver"]["version"], std::string{euxis::kVersion});
    fs::remove_all(dir);
}

// The fingerprint algorithm changed in 0.0.20: a new key, so code
// scanning does not compare old and new values as the same identity.
TEST(Version, FingerprintKeyIsV2) {
    euxis::security::Finding f;
    f.rule_id = "r";
    f.stable_fingerprint = "abc";
    const auto sarif = findings_to_sarif(std::vector<euxis::security::Finding>{f});
    const auto& result = sarif["runs"][0]["results"][0];
    EXPECT_TRUE(result["partialFingerprints"].contains("euxis.stable.v2"));
    EXPECT_FALSE(result["partialFingerprints"].contains("euxis.stable.v1"));
}

}  // namespace
}  // namespace euxis::cli
