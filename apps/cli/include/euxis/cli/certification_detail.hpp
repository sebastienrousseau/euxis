/// @file
/// @brief Internal certification functions exposed for unit testing.
#pragma once

#include "euxis/cli/certification.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace euxis::cli::certification::detail {

namespace fs = std::filesystem;

// Utility helpers
auto check_file(const fs::path& root, const std::string& path) -> bool;
auto full_path(const fs::path& root, const std::string& path) -> std::string;
auto read_file_content(const fs::path& path) -> std::string;
// The real path of `p` (relative to `root`, or absolute) when it is a
// regular file that resolves inside `root`. A symlink out of the target,
// a device or a FIFO yields nullopt: certification never reads those.
auto resolve_target_file(const fs::path& root, const fs::path& p) -> std::optional<fs::path>;
auto read_target_file(const fs::path& root, const fs::path& p) -> std::string;
auto is_target_executable(const fs::path& root, const fs::path& p) -> bool;

// A git identity, as in "Name <email>".
struct Identity {
    std::string name;
    std::string email;
};

// One commit as the commit_signing gate sees it. Trailers are read by
// two git parsers that disagree on a `---` line: `git log`'s
// %(trailers) reads the whole message, `git interpret-trailers --parse`
// stops at the first `---` line, as `git am` does. A trailer counts only
// when both see it.
struct CommitRecord {
    std::string sha;
    char signature{'N'};                     // git's %G? code; 'G' is a good signature
    Identity author;                         // %an, %ae
    Identity committer;                      // %cn, %ce
    bool merge{false};                       // more than one parent (%P)
    std::vector<std::string> log_sign_offs;  // Signed-off-by values, %(trailers)
    int log_assisted_by{0};                  // Assisted-by trailers, %(trailers)
    std::vector<std::string> am_trailers;    // "Key: value" lines, interpret-trailers
    std::string message;                     // raw message, %B
};

// A merge is checked for its signature only: like the DCO app, the gate
// does not ask GitHub, which commits every merge made on github.com, to
// sign off. The sign-off rule follows the kernel's chain ("Sign your work"): one
// or more Signed-off-by trailers, one of them the author's, the last
// one the committer's (whoever applied the commit signs last).
struct CommitCheck {
    bool good_signature{false};
    bool signed_off{false};          // a valid sign-off chain
    bool assisted_by_trailer{true};  // every Assisted-by line is a trailer
    [[nodiscard]] bool ok() const { return good_signature && signed_off && assisted_by_trailer; }
};

// A Signed-off-by value names `who` when its name or its email matches,
// ignoring case.
auto sign_off_names(const std::string& value, const Identity& who) -> bool;

// Records from `git log` output in commit_log_format(); am_trailers is left empty.
auto commit_log_format() -> std::string;
auto parse_commit_log(const std::string& log) -> std::vector<CommitRecord>;
auto check_commit(const CommitRecord& commit) -> CommitCheck;

// Gates
auto gate_commit_signing(const fs::path& target, int window,
                         const std::string& since_ref, bool strict) -> GateResult;
auto gate_unit_test_health(const fs::path& target) -> GateResult;
auto gate_build_integrity(const fs::path& target) -> GateResult;
auto gate_docs_accuracy(const fs::path& target,
                        const std::vector<std::string>& known_commands) -> GateResult;
auto gate_security_critical(const fs::path& target) -> GateResult;

// Quality risk
auto analyze_quality_risk(const fs::path& target) -> QualityRisk;

// Evidence & domain evaluation
auto collect_evidence(const fs::path& target,
                      const std::vector<GateResult>& gates,
                      const QualityRisk& qr) -> std::vector<Evidence>;
auto evaluate_domains(std::vector<DomainDefinition>& definitions,
                      const std::vector<Evidence>& evidence) -> std::vector<DomainResult>;

// Finalization
void finalize_result(RunResult& result);

} // namespace euxis::cli::certification::detail
