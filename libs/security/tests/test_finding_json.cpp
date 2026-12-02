// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief Finding JSON round-trip (WP-M1.5, audit F9: the scan cache
///        kept only part of each finding).

#include "euxis/security/finding_json.hpp"

#include <gtest/gtest.h>

namespace euxis::security {
namespace {

auto full_finding() -> Finding {
    Finding f;
    f.stable_fingerprint = "00ff";
    f.rule_id = "taint/py.input->py.os_system";
    f.message = "Tainted data reaches os.system";
    f.severity = Severity::High;
    f.confidence = Confidence::Verified;
    f.source = RuleSource::LlmInferred;
    f.primary_location = {"a.py", 4, 5, 4, 17, "os.system(x)"};
    f.related_locations = {{"a.py", 3, 5, 3, 20, "x = input()"}, {"a.py", 4, 5, 4, 17, ""}};
    f.cwe = CweRef{"CWE-78", "OS Command Injection", true, 7};
    f.owasp = OwaspCategory::A03_SupplyChainFailures;
    f.quantum = QuantumDeprecation::Rsa;
    f.compliance_taxa = {"euxis:reachable:true", "CWE-78"};
    f.fixes = {FixSuggestion{
        "use subprocess.run", "subprocess.run([x])", {"a.py", 4, 5, 4, 17, ""}, true}};
    f.ensemble_votes = {{"claude", true, 0.75F}};
    f.produced_at = std::chrono::system_clock::time_point{std::chrono::milliseconds{1764633600000}};
    return f;
}

TEST(FindingJson, RoundTripsEveryField) {
    const auto original = full_finding();
    const auto j = to_json(original);
    auto back = finding_from_json(nlohmann::json::parse(j.dump()));
    ASSERT_TRUE(back) << back.error();
    EXPECT_EQ(to_json(*back), j);  // nothing lost on the way
    EXPECT_EQ(back->related_locations.size(), 2U);
    EXPECT_EQ(back->related_locations[0].snippet, "x = input()");
    EXPECT_EQ(back->source, RuleSource::LlmInferred);
    ASSERT_TRUE(back->cwe);
    EXPECT_EQ(back->cwe->top_25_rank, 7);
    EXPECT_EQ(back->fixes.at(0).replacement_text, "subprocess.run([x])");
    EXPECT_EQ(back->ensemble_votes.at(0).provider, "claude");
    EXPECT_EQ(back->produced_at, original.produced_at);
}

TEST(FindingJson, NotAFindingIsAnError) {
    EXPECT_FALSE(finding_from_json(nlohmann::json::array()));
    EXPECT_FALSE(finding_from_json(nlohmann::json{{"rule_id", 3}}));
    EXPECT_FALSE(finding_from_json(nlohmann::json{{"rule_id", "r"}, {"severity", 99}}));
}

}  // namespace
}  // namespace euxis::security
