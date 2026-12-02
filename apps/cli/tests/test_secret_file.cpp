// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief Secret files are 0600 from creation, atomic and never written
///        through a symlink (audit S10).

#include "euxis/cli/secret_file.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace euxis::cli {
namespace {

namespace fs = std::filesystem;

class SecretFile : public ::testing::Test {
   protected:
    fs::path dir;
    mode_t old_umask{};
    void SetUp() override {
        dir = fs::temp_directory_path() /
              ("euxis_secret_" + std::to_string(::getpid()) + "_" +
               ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(dir);
        fs::create_directories(dir);
        old_umask = ::umask(0);  // the most permissive umask a user can have
    }
    void TearDown() override {
        ::umask(old_umask);
        fs::remove_all(dir);
    }
    static auto mode(const fs::path& p) -> mode_t {
        struct stat st{};
        ::lstat(p.c_str(), &st);
        return st.st_mode & 0777;
    }
    static auto read(const fs::path& p) -> std::string {
        std::ifstream in{p};
        std::ostringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }
};

TEST_F(SecretFile, IsOwnerOnlyEvenWithAnOpenUmask) {
    ASSERT_TRUE(write_secret_file(dir / "keys" / "signer.priv", "secret"));
    EXPECT_EQ(mode(dir / "keys" / "signer.priv"), 0600U);
    EXPECT_EQ(read(dir / "keys" / "signer.priv"), "secret");
}

TEST_F(SecretFile, ReplacesAnExistingFileAndItsLooserMode) {
    std::ofstream{dir / "auth.json"} << "old";
    fs::permissions(dir / "auth.json", fs::perms::all);
    ASSERT_TRUE(write_secret_file(dir / "auth.json", "new"));
    EXPECT_EQ(read(dir / "auth.json"), "new");
    EXPECT_EQ(mode(dir / "auth.json"), 0600U);
}

// A symlink planted where the secret goes must not redirect the write.
TEST_F(SecretFile, NeverWritesThroughASymlink) {
    std::ofstream{dir / "victim"} << "untouched";
    fs::create_symlink(dir / "victim", dir / "auth.json");
    ASSERT_TRUE(write_secret_file(dir / "auth.json", "secret"));
    EXPECT_EQ(read(dir / "victim"), "untouched");
    EXPECT_FALSE(fs::is_symlink(dir / "auth.json"));
    EXPECT_EQ(read(dir / "auth.json"), "secret");
}

TEST_F(SecretFile, LeavesNoTemporaryFileBehind) {
    ASSERT_TRUE(write_secret_file(dir / "auth.json", "secret"));
    EXPECT_EQ(std::distance(fs::directory_iterator{dir}, fs::directory_iterator{}), 1);
}

TEST_F(SecretFile, UnwritableFolderIsAnError) {
    std::ofstream{dir / "file"} << "x";
    EXPECT_FALSE(write_secret_file(dir / "file" / "auth.json", "secret"));
}

}  // namespace
}  // namespace euxis::cli
