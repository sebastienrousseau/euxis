#include <gtest/gtest.h>

#include "euxis/sca/npm_lock.hpp"

// NOLINTBEGIN(bugprone-unchecked-optional-access) — gtest ASSERT_TRUE
// guards are invisible to clang-tidy's dataflow; tests can blanket-
// disable per docs/development/clang-tidy-policy.md.

namespace euxis::sca {
namespace {

TEST(NpmLock, ParsesV3WithRootAndDeps) {
    std::string contents = R"({
  "name": "my-app",
  "version": "1.0.0",
  "lockfileVersion": 3,
  "requires": true,
  "packages": {
    "": {
      "name": "my-app",
      "version": "1.0.0",
      "dependencies": {
        "lodash": "^4.17.0"
      },
      "devDependencies": {
        "jest": "^29.0.0"
      }
    },
    "node_modules/lodash": {
      "version": "4.17.21",
      "resolved": "https://registry.npmjs.org/lodash/-/lodash-4.17.21.tgz",
      "integrity": "sha512-AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    },
    "node_modules/jest": {
      "version": "29.7.0",
      "dev": true
    }
  }
})";
    auto p = parse_npm_lock(contents);
    ASSERT_TRUE(p.has_value()) << (p ? "" : p.error().message);
    ASSERT_TRUE(p->root.has_value());
    EXPECT_EQ(p->root->name, "my-app");
    ASSERT_EQ(p->entries.size(), 2U);

    const ManifestEntry* lodash = nullptr;
    const ManifestEntry* jest   = nullptr;
    for (const auto& e : p->entries) {
        if (e.name == "lodash") lodash = &e;
        if (e.name == "jest")   jest   = &e;
    }
    ASSERT_NE(lodash, nullptr);
    ASSERT_NE(jest,   nullptr);
    EXPECT_EQ(lodash->version, "4.17.21");
    EXPECT_TRUE(lodash->is_direct);
    EXPECT_FALSE(lodash->is_dev);
    EXPECT_TRUE(jest->is_dev);
    EXPECT_TRUE(jest->is_direct);
    ASSERT_TRUE(lodash->hash.has_value());
    EXPECT_EQ(lodash->hash->algorithm, euxis::sbom::HashAlgorithm::Sha512);
}

TEST(NpmLock, ParsesScopedPackages) {
    std::string contents = R"({
  "name": "x",
  "version": "1",
  "lockfileVersion": 3,
  "packages": {
    "": {"name": "x", "version": "1"},
    "node_modules/@babel/core": {"version": "7.24.0"}
  }
})";
    auto p = parse_npm_lock(contents);
    ASSERT_TRUE(p.has_value());
    ASSERT_EQ(p->entries.size(), 1U);
    EXPECT_EQ(p->entries[0].ns,      "@babel");
    EXPECT_EQ(p->entries[0].name,    "core");
    EXPECT_EQ(p->entries[0].version, "7.24.0");
}

TEST(NpmLock, RejectsV1) {
    std::string contents = R"({
  "lockfileVersion": 1,
  "packages": {}
})";
    EXPECT_FALSE(parse_npm_lock(contents).has_value());
}

TEST(NpmLock, EmptyPackagesFails) {
    std::string contents = R"({
  "lockfileVersion": 3,
  "packages": {}
})";
    EXPECT_FALSE(parse_npm_lock(contents).has_value());
}

TEST(NpmLock, EcosystemSet) {
    std::string contents = R"({
  "lockfileVersion": 3,
  "packages": {
    "": {"name": "x", "version": "1"},
    "node_modules/y": {"version": "2"}
  }
})";
    auto p = parse_npm_lock(contents);
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p->ecosystem, Ecosystem::Npm);
}

TEST(NpmLock, NestedNodeModulesUsesLastSegment) {
    // "node_modules/x/node_modules/y" → name=y (the deduplicated copy)
    std::string contents = R"({
  "lockfileVersion": 3,
  "packages": {
    "": {"name": "root", "version": "1"},
    "node_modules/x/node_modules/y": {"version": "0.9.0"}
  }
})";
    auto p = parse_npm_lock(contents);
    ASSERT_TRUE(p.has_value());
    ASSERT_EQ(p->entries.size(), 1U);
    EXPECT_EQ(p->entries[0].name,    "y");
    EXPECT_EQ(p->entries[0].version, "0.9.0");
}

// A number too large for a double makes nlohmann::json throw out_of_range,
// not parse_error; it escaped and terminated the scan (found by
// fuzz/fuzz_npm_lock).
TEST(NpmLock, OverflowingNumberIsAParseError) {
    auto result = parse_npm_lock(R"({"name": 1e999999, "lockfileVersion": 3})");
    ASSERT_FALSE(result.has_value());
    EXPECT_NE(result.error().message.find("JSON parse"), std::string::npos);
}

// A member of an unexpected type made value() throw json::type_error,
// which escaped and terminated the scan (found by fuzz/fuzz_npm_lock).
TEST(NpmLock, MemberOfWrongTypeIsAParseError) {
    for (const char* contents :
         {R"({"lockfileVersion": 3, "packages": {"": {"version": []}}})",
          R"({"lockfileVersion": 3, "packages": {"": {"name": 7}}})",
          R"({"lockfileVersion": 3, "packages": {"node_modules/a": {"dev": "yes"}}})"}) {
        auto result = parse_npm_lock(contents);
        ASSERT_FALSE(result.has_value()) << contents;
        EXPECT_NE(result.error().message.find("Unexpected JSON shape"), std::string::npos)
            << contents;
    }
}

// A lockfileVersion that is not an integer 2 or 3 is unsupported. A float
// beyond int's range was converted to int, undefined behaviour (found by
// the Fuzz workflow under UBSan).
TEST(NpmLock, NonIntegerLockfileVersionIsUnsupported) {
    for (const char* contents : {R"({"lockfileVersion": 3.5e125, "packages": {}})",
                                 R"({"lockfileVersion": 3.0, "packages": {}})",
                                 R"({"lockfileVersion": "3", "packages": {}})",
                                 R"({"lockfileVersion": {"x": 1}, "packages": {}})"}) {
        auto result = parse_npm_lock(contents);
        ASSERT_FALSE(result.has_value()) << contents;
        EXPECT_NE(result.error().message.find("Only lockfileVersion 2/3"), std::string::npos)
            << contents;
    }
}

} // namespace
} // namespace euxis::sca

// NOLINTEND(bugprone-unchecked-optional-access)
