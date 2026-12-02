#include <gtest/gtest.h>

#include "euxis/scan/rule.hpp"
#include "euxis/scan/rule_loader.hpp"

// NOLINTBEGIN(bugprone-unchecked-optional-access) — gtest ASSERT_TRUE
// guards are invisible to clang-tidy's dataflow; tests can blanket-
// disable per docs/development/clang-tidy-policy.md.

namespace euxis::scan {
namespace {

TEST(Loader, MinimalSingleRule) {
    auto pack = load_rules_yaml(R"(
rules:
  - id: dangerous-eval
    message: "Use of eval() is dangerous"
    severity: ERROR
    languages: [javascript]
    pattern: eval
)");
    ASSERT_TRUE(pack.has_value()) << (pack ? "" : pack.error().message);
    ASSERT_EQ(pack->rules.size(), 1U);
    const auto& r = pack->rules[0];
    EXPECT_EQ(r.id,       "dangerous-eval");
    EXPECT_EQ(r.message,  "Use of eval() is dangerous");
    EXPECT_EQ(r.severity, RuleSeverity::Error);
    ASSERT_EQ(r.languages.size(), 1U);
    EXPECT_EQ(r.languages[0], euxis::parse::Language::JavaScript);
    EXPECT_EQ(r.pattern.kind, PatternKind::Literal);
    EXPECT_EQ(r.pattern.text, "eval");
}

TEST(Loader, CompositePattern) {
    auto pack = load_rules_yaml(R"(
rules:
  - id: insecure-deserialization
    message: "Insecure deserialization"
    severity: ERROR
    languages: [python]
    patterns:
      - pattern: pickle
      - pattern: loads
)");
    ASSERT_TRUE(pack.has_value());
    ASSERT_EQ(pack->rules.size(), 1U);
    EXPECT_EQ(pack->rules[0].pattern.kind,           PatternKind::Composite);
    ASSERT_EQ(pack->rules[0].pattern.children.size(), 2U);
    EXPECT_EQ(pack->rules[0].pattern.children[0].text, "pickle");
    EXPECT_EQ(pack->rules[0].pattern.children[1].text, "loads");
}

TEST(Loader, AlternationPattern) {
    auto pack = load_rules_yaml(R"(
rules:
  - id: weak-hash
    message: "Weak cryptographic hash"
    severity: WARNING
    languages: [python]
    pattern-either:
      - pattern: md5
      - pattern: sha1
)");
    ASSERT_TRUE(pack.has_value());
    EXPECT_EQ(pack->rules[0].pattern.kind, PatternKind::Alternation);
    ASSERT_EQ(pack->rules[0].pattern.children.size(), 2U);
}

TEST(Loader, MetadataExtractsCweAndOwasp) {
    auto pack = load_rules_yaml(R"(
rules:
  - id: xss
    message: "XSS"
    severity: ERROR
    languages: [javascript]
    pattern: innerHTML
    metadata:
      cwe: "CWE-79"
      owasp: "A03:2025"
      references:
        - https://owasp.org/Top10/2025/A03_2025-Software_Supply_Chain_Failures/
)");
    ASSERT_TRUE(pack.has_value());
    const auto& r = pack->rules[0];
    ASSERT_TRUE(r.metadata.primary_cwe.has_value());
    EXPECT_EQ(*r.metadata.primary_cwe, "CWE-79");
    ASSERT_TRUE(r.metadata.primary_owasp.has_value());
    EXPECT_EQ(*r.metadata.primary_owasp,
              euxis::security::OwaspCategory::A03_SupplyChainFailures);
    ASSERT_EQ(r.metadata.references.size(), 1U);
}

TEST(Loader, MetadataListsAreReduced) {
    // CWE and OWASP both surface as a list head when the YAML uses a sequence.
    auto pack = load_rules_yaml(R"(
rules:
  - id: x
    message: "x"
    severity: WARNING
    pattern: x
    metadata:
      cwe:
        - "CWE-22"
        - "CWE-23"
      owasp:
        - "A01"
)");
    ASSERT_TRUE(pack.has_value());
    EXPECT_EQ(*pack->rules[0].metadata.primary_cwe, "CWE-22");
    EXPECT_EQ(*pack->rules[0].metadata.primary_owasp,
              euxis::security::OwaspCategory::A01_BrokenAccessControl);
}

TEST(Loader, EmptyLanguagesMeansUniversal) {
    auto pack = load_rules_yaml(R"(
rules:
  - id: secret
    message: "Looks like a secret"
    severity: WARNING
    pattern: AWS_ACCESS_KEY_ID
)");
    ASSERT_TRUE(pack.has_value());
    EXPECT_TRUE(pack->rules[0].languages.empty());
}

TEST(Loader, MultipleRulesPreserveOrder) {
    auto pack = load_rules_yaml(R"(
rules:
  - id: r1
    message: "rule 1"
    severity: INFO
    pattern: foo
  - id: r2
    message: "rule 2"
    severity: ERROR
    pattern: bar
  - id: r3
    message: "rule 3"
    severity: WARNING
    pattern: baz
)");
    ASSERT_TRUE(pack.has_value());
    ASSERT_EQ(pack->rules.size(), 3U);
    EXPECT_EQ(pack->rules[0].id, "r1");
    EXPECT_EQ(pack->rules[1].id, "r2");
    EXPECT_EQ(pack->rules[2].id, "r3");
}

TEST(Loader, MissingIdIsAnError) {
    auto pack = load_rules_yaml(R"(
rules:
  - message: "missing id"
    severity: ERROR
    pattern: x
)");
    EXPECT_FALSE(pack.has_value());
}

TEST(Loader, MissingMessageIsAnError) {
    auto pack = load_rules_yaml(R"(
rules:
  - id: no-message
    severity: ERROR
    pattern: x
)");
    EXPECT_FALSE(pack.has_value());
}

TEST(Loader, MissingRulesKeyIsAnError) {
    auto pack = load_rules_yaml("not_rules: []");
    EXPECT_FALSE(pack.has_value());
}

TEST(Loader, MalformedYamlIsAnError) {
    auto pack = load_rules_yaml("not: a [valid yaml :::");
    EXPECT_FALSE(pack.has_value());
}

// WP-M1.5: a rule that cannot be honoured fails the load, naming the
// rule and the line, instead of loading as a pattern that never (or
// always) matches.
struct BadRule {
    const char* name;
    const char* yaml;
    const char* message;
    int line;
};

class LoaderFailsClosed : public ::testing::TestWithParam<BadRule> {};

TEST_P(LoaderFailsClosed, NamesTheRuleAndTheLine) {
    auto loaded = load_rules_yaml(GetParam().yaml);
    ASSERT_FALSE(loaded) << GetParam().name;
    EXPECT_NE(loaded.error().message.find(GetParam().message), std::string::npos)
        << loaded.error().message;
    EXPECT_NE(loaded.error().message.find("'bad'"), std::string::npos) << loaded.error().message;
    EXPECT_EQ(loaded.error().line, GetParam().line) << loaded.error().message;
}

INSTANTIATE_TEST_SUITE_P(
    Cases, LoaderFailsClosed,
    ::testing::Values(
        BadRule{"unknown language",
                "rules:\n  - id: bad\n    message: m\n    languages: [python, klingon]\n    "
                "pattern: x\n",
                "unknown language 'klingon'", 4},
        BadRule{"empty pattern", "rules:\n  - id: bad\n    message: m\n    pattern: \"\"\n",
                "empty", 4},
        BadRule{"pattern is a map",
                "rules:\n  - id: bad\n    message: m\n    pattern:\n      a: b\n", "must be text",
                5},
        BadRule{"no pattern", "rules:\n  - id: bad\n    message: m\n", "no pattern", 2},
        BadRule{"empty patterns", "rules:\n  - id: bad\n    message: m\n    patterns: []\n",
                "non-empty list", 4},
        BadRule{"metavariable",
                "rules:\n  - id: bad\n    message: m\n    patterns:\n      - pattern: x\n      - "
                "metavariable-regex: {metavariable: $X, regex: y}\n",
                "metavariable", 6}),
    [](const auto& param_info) {
        std::string name = param_info.param.name;
        for (auto& c : name)
            if (c == ' ')
                c = '_';
        return name;
    });

TEST(Loader, UnknownSeverityFallsBackToWarning) {
    // Forgiving: rule with unknown severity still loads, just at
    // the default. The id/message are real; severity falls through.
    auto pack = load_rules_yaml(R"(
rules:
  - id: weird-severity
    message: "rule with weird severity"
    severity: WHATEVER
    pattern: x
)");
    ASSERT_TRUE(pack.has_value());
    EXPECT_EQ(pack->rules[0].severity, RuleSeverity::Warning);
}

} // namespace
} // namespace euxis::scan

// NOLINTEND(bugprone-unchecked-optional-access)
