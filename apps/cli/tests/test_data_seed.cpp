// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief Finding the data folder shipped with a release and seeding
///        the user's data folder from it.

#include "euxis/cli/data_seed.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>

namespace euxis::cli {
namespace {

namespace fs = std::filesystem;

class DataSeed : public ::testing::Test {
   protected:
    fs::path root;
    fs::path shipped;
    fs::path data;

    void SetUp() override {
        root = fs::temp_directory_path() /
               ("euxis_data_seed_" + std::to_string(::getpid()) + "_" +
                ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(root);
        shipped = root / "prefix" / "share" / "euxis" / "data";
        data = root / "home" / ".euxis" / "data";
        write(shipped / "config" / "playbooks" / "verify-everything.json", "{\"v\":2}\n");
        write(shipped / "agents" / "reviewer.md", "# reviewer\n");
    }
    void TearDown() override { fs::remove_all(root); }

    static void write(const fs::path& path, const std::string& text) {
        fs::create_directories(path.parent_path());
        std::ofstream{path} << text;
    }
    static auto read(const fs::path& path) -> std::string {
        std::ifstream in{path};
        std::ostringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }
};

// .deb, .rpm and Homebrew: <prefix>/bin/euxis, <prefix>/share/euxis/data.
TEST_F(DataSeed, FindsTheShareBesideBin) {
    EXPECT_EQ(find_shipped_data(root / "prefix" / "bin" / "euxis"), shipped);
}

// Release tarball and image: the binary and share/ side by side.
TEST_F(DataSeed, FindsTheShareNextToTheBinary) {
    EXPECT_EQ(find_shipped_data(root / "prefix" / "euxis"), shipped);
}

TEST_F(DataSeed, NothingShippedIsNullopt) {
    EXPECT_EQ(find_shipped_data(root / "elsewhere" / "bin" / "euxis"), std::nullopt);
    EXPECT_EQ(find_shipped_data(fs::path{}), std::nullopt);
}

TEST_F(DataSeed, FirstRunCopiesEverything) {
    auto seeded = seed_data(shipped, data, "v0.0.20");
    ASSERT_TRUE(seeded) << seeded.error();
    EXPECT_EQ(seeded->copied, 2U);
    EXPECT_EQ(read(data / "config" / "playbooks" / "verify-everything.json"), "{\"v\":2}\n");
    EXPECT_EQ(read(data / "agents" / "reviewer.md"), "# reviewer\n");
}

TEST_F(DataSeed, SameVersionCopiesNothing) {
    ASSERT_TRUE(seed_data(shipped, data, "v0.0.20"));
    fs::remove(data / "agents" / "reviewer.md");  // the user deleted it
    auto again = seed_data(shipped, data, "v0.0.20");
    ASSERT_TRUE(again);
    EXPECT_EQ(again->copied, 0U);
    EXPECT_FALSE(fs::exists(data / "agents" / "reviewer.md"));
}

// An upgrade adds the new release's new files and keeps every file
// the user has, edited or not.
TEST_F(DataSeed, UpgradeAddsNewFilesAndOverwritesNothing) {
    ASSERT_TRUE(seed_data(shipped, data, "v0.0.20"));
    write(data / "agents" / "reviewer.md", "# my reviewer\n");
    write(shipped / "agents" / "auditor.md", "# auditor\n");
    auto upgraded = seed_data(shipped, data, "v0.0.21");
    ASSERT_TRUE(upgraded) << upgraded.error();
    EXPECT_EQ(upgraded->copied, 1U);
    EXPECT_EQ(read(data / "agents" / "auditor.md"), "# auditor\n");
    EXPECT_EQ(read(data / "agents" / "reviewer.md"), "# my reviewer\n");
}

// A data folder euxis did not seed (a source checkout, a hand-made
// setup) is never written to.
TEST_F(DataSeed, LeavesAnUnseededDataFolderAlone) {
    write(data / "config" / "playbooks" / "verify-everything.json", "{\"mine\":1}\n");
    auto seeded = seed_data(shipped, data, "v0.0.20");
    ASSERT_TRUE(seeded);
    EXPECT_EQ(seeded->copied, 0U);
    EXPECT_FALSE(fs::exists(data / "agents" / "reviewer.md"));
    EXPECT_EQ(read(data / "config" / "playbooks" / "verify-everything.json"), "{\"mine\":1}\n");
}

TEST_F(DataSeed, SymlinksInTheShippedFolderAreNotFollowed) {
    write(root / "secret.txt", "secret\n");
    fs::create_symlink(root / "secret.txt", shipped / "agents" / "link.md");
    ASSERT_TRUE(seed_data(shipped, data, "v0.0.20"));
    EXPECT_FALSE(fs::exists(data / "agents" / "link.md"));
    EXPECT_EQ(read(root / "secret.txt"), "secret\n");
}

TEST_F(DataSeed, UnwritableHomeIsAnError) {
    write(root / "home" / ".euxis", "a file, not a folder\n");
    EXPECT_FALSE(seed_data(shipped, data, "v0.0.20"));
}

#ifdef __linux__
TEST(ExecutablePath, IsThisTestBinary) {
    EXPECT_EQ(executable_path().filename(), "euxis-cli-cpp_tests");
}
#endif

}  // namespace
}  // namespace euxis::cli
