// The commit_signing gate: a good signature, a sign-off chain (the
// author's Signed-off-by, the committer's last) and parseable
// Assisted-by trailers on every commit.

#include "euxis/cli/certification_detail.hpp"
#include "euxis/cli/process.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace euxis::cli::certification {
namespace {

namespace fs = std::filesystem;
using detail::check_commit;
using detail::CommitRecord;
using detail::gate_commit_signing;
using detail::Identity;
using detail::parse_commit_log;
using detail::sign_off_names;

constexpr const char* kAuthor = "Test <test@test.com>";
constexpr const char* kSignOff = "Signed-off-by: Test <test@test.com>";
constexpr const char* kBot = "dependabot[bot]";
constexpr const char* kBotEmail = "49699333+dependabot[bot]@users.noreply.github.com";
constexpr const char* kBotSignOff = "dependabot[bot] <support@github.com>";
constexpr const char* kLegacyFooter =
    "---\n"
    "THE ARCHITECT \xe1\x9b\xab Test \xe1\x9b\xab https://author.example\n"
    "THE ENGINE \xe1\x9b\x9e EUXIS \xe1\x9b\xab Engine \xe1\x9b\xab https://engine.example\n";

// A signed commit whose trailers both git parsers read the same way.
auto good_record() -> CommitRecord {
    CommitRecord c;
    c.sha = "abc";
    c.signature = 'G';
    c.author = {"Test", "test@test.com"};
    c.committer = c.author;
    c.log_sign_offs = {kAuthor};
    c.am_trailers = {kSignOff};
    c.message = std::string("feat: thing\n\n") + kSignOff + "\n";
    return c;
}

// =====================================================================
//  check_commit
// =====================================================================

TEST(CheckCommit, SignedAndSignedOffByAuthorPasses) {
    EXPECT_TRUE(check_commit(good_record()).ok());
}

TEST(CheckCommit, OnlyGoodSignatureCounts) {
    for (char code : {'U', 'B', 'X', 'Y', 'R', 'E', 'N'}) {
        auto c = good_record();
        c.signature = code;
        EXPECT_FALSE(check_commit(c).good_signature) << code;
    }
}

TEST(CheckCommit, MissingSignOffFails) {
    auto c = good_record();
    c.log_sign_offs.clear();
    c.am_trailers.clear();
    EXPECT_FALSE(check_commit(c).signed_off);
}

// A cherry-picked Dependabot commit: Dependabot signs off with another
// address, and whoever applied it signs last.
TEST(CheckCommit, DependabotChainPasses) {
    auto c = good_record();
    c.author = {kBot, kBotEmail};
    c.log_sign_offs = {kBotSignOff, kAuthor};
    c.am_trailers = {std::string("Signed-off-by: ") + kBotSignOff, kSignOff};
    EXPECT_TRUE(check_commit(c).ok());
}

TEST(CheckCommit, LastSignOffNotCommitterFails) {
    auto c = good_record();
    c.log_sign_offs.push_back("Other <o@example.com>");
    c.am_trailers.push_back("Signed-off-by: Other <o@example.com>");
    EXPECT_FALSE(check_commit(c).signed_off);
}

TEST(CheckCommit, CommitterWithoutSignOffFails) {
    auto c = good_record();
    c.committer = {"Other", "o@example.com"};
    EXPECT_FALSE(check_commit(c).signed_off);
}

TEST(CheckCommit, ParsersDisagreeOnChainFails) {
    auto c = good_record();
    c.log_sign_offs = {kBotSignOff, kAuthor};
    c.am_trailers = {kSignOff};
    c.author = {kBot, kBotEmail};
    EXPECT_FALSE(check_commit(c).signed_off);
}

// A merge made on github.com: GitHub commits it and nobody signs off.
TEST(CheckCommit, MergeIsCheckedForSignatureOnly) {
    auto c = good_record();
    c.merge = true;
    c.committer = {"GitHub", "noreply@github.com"};
    c.log_sign_offs.clear();
    c.am_trailers.clear();
    c.message = "Merge pull request #1\n\nAssisted-by: Agent:model\n\nmore\n";
    EXPECT_TRUE(check_commit(c).ok());
    c.signature = 'N';
    EXPECT_FALSE(check_commit(c).ok());
}

TEST(SignOffNames, NameOrEmailIgnoringCase) {
    const Identity who{"Test User", "Test@Example.com"};
    EXPECT_TRUE(sign_off_names("test user <other@example.com>", who));
    EXPECT_TRUE(sign_off_names("Someone <test@example.COM>", who));
    EXPECT_TRUE(sign_off_names("  Test User  ", who));
    EXPECT_FALSE(sign_off_names("Other <other@example.com>", who));
    EXPECT_FALSE(sign_off_names("<>", Identity{"", ""}));
}

TEST(CheckCommit, SignOffBySomeoneElseFails) {
    auto c = good_record();
    c.log_sign_offs = {"Other <o@example.com>"};
    c.am_trailers = {"Signed-off-by: Other <o@example.com>"};
    EXPECT_FALSE(check_commit(c).signed_off);
}

TEST(CheckCommit, SignOffGitAmWouldDropFails) {
    // After a `---` line: git log reads it, git am does not.
    auto c = good_record();
    c.am_trailers.clear();
    EXPECT_FALSE(check_commit(c).signed_off);
}

TEST(CheckCommit, AssistedByTrailerPasses) {
    auto c = good_record();
    c.message += "Assisted-by: Agent:model\n";
    c.log_assisted_by = 1;
    c.am_trailers.push_back("Assisted-by: Agent:model");
    EXPECT_TRUE(check_commit(c).ok());
}

TEST(CheckCommit, AssistedByOutsideTrailersFails) {
    auto c = good_record();
    c.message =
        std::string("feat: thing\n\nassisted-by: Agent:model\n\nmore\n\n") + kSignOff + "\n";
    EXPECT_FALSE(check_commit(c).assisted_by_trailer);
}

// =====================================================================
//  parse_commit_log
// =====================================================================

TEST(ParseCommitLog, ReadsEveryField) {
    std::string log = std::string("\naaa\x1fG\x1f") + kBot + "\x1f" + kBotEmail +
                      "\x1fTest\x1ftest@test.com\x1fp1\x1f" + kBotSignOff + "\x1d" + kAuthor +
                      "\x1f" + "Agent:model\x1f" +
                      "feat: x\n\nbody\x1f with a stray separator\n\x1e\n" +
                      "bbb\x1fN\x1fTest\x1ftest@test.com\x1fTest\x1ftest@test.com" +
                      "\x1fp1 p2\x1f\x1f\x1f" + "fix: y\n\x1e\n";
    auto commits = parse_commit_log(log);
    ASSERT_EQ(commits.size(), 2u);
    EXPECT_EQ(commits[0].sha, "aaa");
    EXPECT_EQ(commits[0].signature, 'G');
    EXPECT_EQ(commits[0].author.name, kBot);
    EXPECT_EQ(commits[0].author.email, kBotEmail);
    EXPECT_EQ(commits[0].committer.name, "Test");
    EXPECT_EQ(commits[0].committer.email, "test@test.com");
    EXPECT_EQ(commits[0].log_sign_offs.size(), 2u);
    EXPECT_EQ(commits[0].log_assisted_by, 1);
    EXPECT_EQ(commits[0].message, "feat: x\n\nbody\x1f with a stray separator\n");
    EXPECT_FALSE(commits[0].merge);
    EXPECT_TRUE(commits[1].merge);
    EXPECT_EQ(commits[1].signature, 'N');
    EXPECT_TRUE(commits[1].log_sign_offs.empty());
    EXPECT_EQ(commits[1].log_assisted_by, 0);
}

TEST(ParseCommitLog, EmptyLogHasNoCommits) {
    EXPECT_TRUE(parse_commit_log("").empty());
    EXPECT_TRUE(parse_commit_log("\n").empty());
}

// =====================================================================
//  gate_commit_signing on real, SSH-signed commits
// =====================================================================

class CommitSigningGateTest : public ::testing::Test {
   protected:
    void SetUp() override {
        root_ = fs::temp_directory_path() / ("euxis_cert_commits_" + std::to_string(getpid()));
        fs::remove_all(root_);
        fs::create_directories(root_ / "repo");
        if (!Process::available("ssh-keygen"))
            GTEST_SKIP() << "ssh-keygen not installed";
        auto key = (root_ / "key").string();
        auto keygen =
            Process::run("ssh-keygen", {"-q", "-t", "ed25519", "-N", "", "-C", "test", "-f", key});
        ASSERT_TRUE(keygen.success()) << keygen.stderr_output;
        std::ifstream pub(key + ".pub");
        std::string pubkey((std::istreambuf_iterator<char>(pub)), std::istreambuf_iterator<char>());
        std::ofstream(root_ / "allowed") << "test@test.com namespaces=\"git\" " << pubkey;
        git({"init", "-q"});
        git({"config", "user.name", "Test"});
        git({"config", "user.email", "test@test.com"});
        git({"config", "core.hooksPath", (root_ / "no-hooks").string()});
        git({"config", "gpg.format", "ssh"});
        git({"config", "user.signingkey", key + ".pub"});
        git({"config", "gpg.ssh.allowedSignersFile", (root_ / "allowed").string()});
    }

    void TearDown() override { fs::remove_all(root_); }

    void git(const std::vector<std::string>& args) {
        std::vector<std::string> full = {"-C", repo().string()};
        full.insert(full.end(), args.begin(), args.end());
        auto proc = Process::run("git", full);
        ASSERT_TRUE(proc.success()) << proc.stderr_output;
    }

    // Committed by Test; `author` ("Name <email>") overrides the author.
    void commit_signed(const std::string& message, const std::string& author = "") {
        std::ofstream(root_ / "msg") << message;
        std::vector<std::string> args = {"commit",        "-q", "-S",
                                         "--allow-empty", "-F", (root_ / "msg").string()};
        if (!author.empty())
            args.push_back("--author=" + author);
        git(args);
    }

    [[nodiscard]] auto repo() const -> fs::path { return root_ / "repo"; }

    fs::path root_;
};

TEST_F(CommitSigningGateTest, SignedAndSignedOffPasses) {
    commit_signed(std::string("feat: thing\n\nbody\n\n") + kSignOff +
                  "\nAssisted-by: Agent:model\n");
    auto g = gate_commit_signing(repo(), 5, "", false);
    EXPECT_EQ(g.status, "pass") << g.detail;
    EXPECT_EQ(g.data["signed"], 1);
    EXPECT_EQ(g.data["unsigned"], 0);
    EXPECT_EQ(g.data["signed_off"], 1);
    EXPECT_EQ(g.data["assisted_by_not_trailer"], 0);
}

// The gate used to pass any signed commit; a signature alone no longer does.
TEST_F(CommitSigningGateTest, SignedWithoutSignOffFails) {
    commit_signed("feat: thing\n\nbody\n");
    auto g = gate_commit_signing(repo(), 5, "", false);
    EXPECT_EQ(g.status, "fail") << g.detail;
    EXPECT_EQ(g.data["signed"], 1);
    EXPECT_EQ(g.data["signed_off"], 0);
}

// The retired branding footer as its own paragraph after the sign-off:
// git log no longer reads the sign-off as a trailer.
TEST_F(CommitSigningGateTest, BrandingFooterAfterSignOffFails) {
    commit_signed(std::string("feat: thing\n\nbody\n\n") + kSignOff + "\n\n" + kLegacyFooter);
    auto g = gate_commit_signing(repo(), 5, "", false);
    EXPECT_EQ(g.status, "fail") << g.detail;
    EXPECT_EQ(g.data["signed_off"], 0);
}

// The footer above the trailers: git am stops at `---` and drops them.
TEST_F(CommitSigningGateTest, BrandingFooterBeforeSignOffFails) {
    commit_signed(std::string("feat: thing\n\nbody\n\n") + kLegacyFooter + kSignOff + "\n");
    auto g = gate_commit_signing(repo(), 5, "", false);
    EXPECT_EQ(g.status, "fail") << g.detail;
    EXPECT_EQ(g.data["signed_off"], 0);
}

TEST_F(CommitSigningGateTest, AssistedByInBodyFails) {
    commit_signed(std::string("feat: thing\n\nAssisted-by: Agent:model\n\nmore\n\n") + kSignOff +
                  "\n");
    auto g = gate_commit_signing(repo(), 5, "", false);
    EXPECT_EQ(g.status, "fail") << g.detail;
    EXPECT_EQ(g.data["signed_off"], 1);
    EXPECT_EQ(g.data["assisted_by_not_trailer"], 1);
    EXPECT_NE(g.detail.find("Assisted-by"), std::string::npos);
}

TEST_F(CommitSigningGateTest, OneBadCommitOfTwoIsPartial) {
    commit_signed(std::string("feat: one\n\n") + kSignOff + "\n");
    commit_signed("feat: two\n");
    auto g = gate_commit_signing(repo(), 5, "", false);
    EXPECT_EQ(g.status, "partial") << g.detail;
    EXPECT_EQ(g.detail, "2/2 signed, 1/2 with a valid sign-off chain");
}

TEST_F(CommitSigningGateTest, MergeWithoutSignOffIsSkipped) {
    commit_signed(std::string("feat: base\n\n") + kSignOff + "\n");
    git({"checkout", "-q", "-b", "topic"});
    commit_signed(std::string("feat: topic\n\n") + kSignOff + "\n");
    git({"checkout", "-q", "-"});
    commit_signed(std::string("feat: main\n\n") + kSignOff + "\n");
    git({"merge", "-q", "--no-ff", "-S", "-m", "Merge branch 'topic'", "topic"});
    auto g = gate_commit_signing(repo(), 5, "", false);
    EXPECT_EQ(g.status, "pass") << g.detail;
    EXPECT_EQ(g.data["merges"], 1);
    EXPECT_EQ(g.data["signed_off"], 3);
    EXPECT_EQ(g.detail,
              "4/4 signed, 3/3 with a valid sign-off chain, merges checked for signature only: 1");
}

// A cherry-picked Dependabot commit: Dependabot's sign-off, then the
// committer's.
TEST_F(CommitSigningGateTest, DependabotChainPasses) {
    commit_signed(std::string("build(deps): bump x\n\nSigned-off-by: ") + kBotSignOff + "\n" +
                      kSignOff + "\n",
                  std::string(kBot) + " <" + kBotEmail + ">");
    auto g = gate_commit_signing(repo(), 5, "", false);
    EXPECT_EQ(g.status, "pass") << g.detail;
    EXPECT_EQ(g.data["signed_off"], 1);
}

TEST_F(CommitSigningGateTest, LastSignOffNotCommitterFails) {
    // The author signed off, but the last sign-off is not the committer's.
    commit_signed(std::string("build(deps): bump x\n\nSigned-off-by: ") + kBotSignOff +
                      "\nSigned-off-by: Other <o@example.com>\n",
                  std::string(kBot) + " <" + kBotEmail + ">");
    auto g = gate_commit_signing(repo(), 5, "", false);
    EXPECT_EQ(g.status, "fail") << g.detail;
    EXPECT_EQ(g.data["signed_off"], 0);
}

}  // namespace
}  // namespace euxis::cli::certification
