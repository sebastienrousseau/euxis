/// @file
/// @brief The commit_signing gate: every commit in the window carries a
/// good signature, a sign-off chain (the author's Signed-off-by, the
/// committer's last) and, when an agent helped, an Assisted-by line that
/// git reads as a trailer. Merges are checked for their signature only.

#include "euxis/cli/certification_detail.hpp"
#include "euxis/cli/process.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <sstream>
#include <utility>

namespace euxis::cli::certification::detail {

namespace {

constexpr char kFieldSep = '\x1f';
constexpr char kRecordSep = '\x1e';
constexpr char kItemSep = '\x1d';
constexpr int kHeaderFields = 9;  // every field before the message
constexpr int kGitTimeoutSeconds = 15;

auto split(const std::string& text, char sep) -> std::vector<std::string> {
    std::vector<std::string> parts;
    std::istringstream in(text);
    std::string part;
    while (std::getline(in, part, sep))
        parts.push_back(part);
    return parts;
}

auto lower(std::string text) -> std::string {
    std::ranges::transform(text, text.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

auto trim(const std::string& text) -> std::string {
    const auto first = text.find_first_not_of(' ');
    if (first == std::string::npos)
        return {};
    return text.substr(first, text.find_last_not_of(' ') - first + 1);
}

// "Name <email>"; a value without <...> is all name.
auto parse_identity(const std::string& value) -> Identity {
    const auto open = value.find('<');
    const auto close = value.rfind('>');
    if (open == std::string::npos || close == std::string::npos || close < open)
        return {trim(value), ""};
    return {trim(value.substr(0, open)), trim(value.substr(open + 1, close - open - 1))};
}

auto same_text(const std::string& a, const std::string& b) -> bool {
    return !a.empty() && lower(a) == lower(b);
}

// True when `line` starts with `key`, ignoring case as git does for
// trailer keys. `key` is lower case.
auto starts_with_key(const std::string& line, const std::string& key) -> bool {
    if (line.size() < key.size())
        return false;
    return std::equal(key.begin(), key.end(), line.begin(), [](char k, char c) {
        return k == static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    });
}

auto count_lines_with_key(const std::string& text, const std::string& key) -> std::size_t {
    std::size_t count = 0;
    for (const auto& line : split(text, '\n')) {
        if (starts_with_key(line, key))
            ++count;
    }
    return count;
}

// Values of the "Key: value" lines `git interpret-trailers --parse` printed.
auto trailer_values(const std::vector<std::string>& trailers, const std::string& key)
    -> std::vector<std::string> {
    std::vector<std::string> values;
    for (const auto& line : trailers) {
        if (!starts_with_key(line, key))
            continue;
        auto value = line.substr(key.size());
        value.erase(0, value.find_first_not_of(' '));
        values.push_back(value);
    }
    return values;
}

// The fields before the message, and where the message starts.
auto split_header(const std::string& raw)
    -> std::optional<std::pair<std::vector<std::string>, std::size_t>> {
    std::size_t pos = raw.find_first_not_of('\n');
    if (pos == std::string::npos)
        return std::nullopt;
    std::vector<std::string> fields;
    while (fields.size() < kHeaderFields) {
        auto end = raw.find(kFieldSep, pos);
        if (end == std::string::npos)
            return std::nullopt;
        fields.push_back(raw.substr(pos, end - pos));
        pos = end + 1;
    }
    return std::pair{fields, pos};
}

// sha, %G?, author name and email, committer name and email, parents,
// Signed-off-by values, Assisted-by values, message. The message is
// last, so a separator inside it cannot shift the rest.
auto parse_record(const std::string& raw) -> std::optional<CommitRecord> {
    auto header = split_header(raw);
    if (!header)
        return std::nullopt;
    const auto& [fields, pos] = *header;
    CommitRecord c;
    c.sha = fields[0];
    c.signature = fields[1].empty() ? 'N' : fields[1].front();
    c.author = {fields[2], fields[3]};
    c.committer = {fields[4], fields[5]};
    c.merge = split(fields[6], ' ').size() > 1;
    c.log_sign_offs = split(fields[7], kItemSep);
    c.log_assisted_by = static_cast<int>(split(fields[8], kItemSep).size());
    c.message = raw.substr(pos);
    return c;
}

// The kernel's chain: one or more sign-offs, read the same by both
// parsers, one of them the author's and the last the committer's.
auto valid_sign_off_chain(const CommitRecord& c) -> bool {
    const auto& sign_offs = c.log_sign_offs;
    if (sign_offs.empty() || trailer_values(c.am_trailers, "signed-off-by:") != sign_offs)
        return false;
    const bool by_author = std::ranges::any_of(
        sign_offs, [&c](const std::string& v) { return sign_off_names(v, c.author); });
    return by_author && sign_off_names(sign_offs.back(), c.committer);
}

// Merges are checked for their signature only.
auto check_merge(CommitCheck check) -> CommitCheck {
    check.signed_off = true;
    check.assisted_by_trailer = true;
    return check;
}

auto read_am_trailers(const fs::path& target, const std::string& message)
    -> std::vector<std::string> {
    auto proc =
        Process::run_with_input("git", {"-C", target.string(), "interpret-trailers", "--parse"},
                                message, kGitTimeoutSeconds);
    return proc.success() ? split(proc.stdout_output, '\n') : std::vector<std::string>{};
}

struct Tally {
    int total{0};
    int good_signature{0};
    int signed_off{0};
    int assisted_by_not_trailer{0};
    int merges{0};  // checked for their signature only
    int ok{0};
};

auto tally(const std::vector<CommitRecord>& commits) -> Tally {
    Tally t;
    for (const auto& commit : commits) {
        auto check = check_commit(commit);
        ++t.total;
        t.merges += commit.merge ? 1 : 0;
        t.signed_off += check.signed_off && !commit.merge ? 1 : 0;
        t.good_signature += check.good_signature ? 1 : 0;
        t.assisted_by_not_trailer += check.assisted_by_trailer ? 0 : 1;
        t.ok += check.ok() ? 1 : 0;
    }
    return t;
}

auto status_of(const Tally& t) -> std::string {
    if (t.total == 0)
        return "partial";
    if (t.ok == t.total)
        return "pass";
    return t.ok > 0 ? "partial" : "fail";
}

auto describe(const Tally& t) -> std::string {
    if (t.total == 0)
        return "No commits in scope";
    const auto commits = t.total - t.merges;
    auto detail = std::to_string(t.good_signature) + "/" + std::to_string(t.total) + " signed, " +
                  std::to_string(t.signed_off) + "/" + std::to_string(commits) +
                  " with a valid sign-off chain";
    if (t.assisted_by_not_trailer > 0)
        detail += ", " + std::to_string(t.assisted_by_not_trailer) +
                  " with an Assisted-by line git does not read as a trailer";
    if (t.merges > 0)
        detail += ", merges checked for signature only: " + std::to_string(t.merges);
    return detail;
}

auto log_args(const fs::path& target, int window, const std::string& since_ref)
    -> std::vector<std::string> {
    std::vector<std::string> args = {"-C", target.string(), "log"};
    if (!since_ref.empty())
        args.push_back(since_ref + "..HEAD");
    args.push_back(commit_log_format());
    args.emplace_back("-n");
    args.push_back(std::to_string(window));
    return args;
}

}  // namespace

auto commit_log_format() -> std::string {
    return "--format=%H%x1f%G?%x1f%an%x1f%ae%x1f%cn%x1f%ce%x1f%P%x1f"
           "%(trailers:key=Signed-off-by,valueonly,separator=%x1d)%x1f"
           "%(trailers:key=Assisted-by,valueonly,separator=%x1d)%x1f%B%x1e";
}

auto sign_off_names(const std::string& value, const Identity& who) -> bool {
    const auto id = parse_identity(value);
    return same_text(id.name, who.name) || same_text(id.email, who.email);
}

auto parse_commit_log(const std::string& log) -> std::vector<CommitRecord> {
    std::vector<CommitRecord> commits;
    for (const auto& raw : split(log, kRecordSep)) {
        if (auto commit = parse_record(raw))
            commits.push_back(std::move(*commit));
    }
    return commits;
}

auto check_commit(const CommitRecord& commit) -> CommitCheck {
    const auto am_assisted_by = trailer_values(commit.am_trailers, "assisted-by:").size();
    const auto assisted_by_lines = count_lines_with_key(commit.message, "assisted-by:");
    CommitCheck check;
    check.good_signature = commit.signature == 'G';
    if (commit.merge)
        return check_merge(check);
    check.signed_off = valid_sign_off_chain(commit);
    check.assisted_by_trailer =
        static_cast<std::size_t>(commit.log_assisted_by) == assisted_by_lines &&
        am_assisted_by == assisted_by_lines;
    return check;
}

auto gate_commit_signing(const fs::path& target, int window, const std::string& since_ref,
                         bool strict) -> GateResult {
    GateResult g;
    g.name = "commit_signing";
    g.blocking = strict;  // only blocking in strict mode

    auto proc = Process::run("git", log_args(target, window, since_ref), kGitTimeoutSeconds);
    if (!proc.success()) {
        g.status = "fail";
        g.detail = "Could not read git log";
        g.data = {{"window", window}, {"signed", 0}, {"unsigned", 0}, {"status", "error"}};
        return g;
    }

    auto commits = parse_commit_log(proc.stdout_output);
    for (auto& commit : commits)
        commit.am_trailers = read_am_trailers(target, commit.message);
    const auto t = tally(commits);

    g.status = status_of(t);
    g.detail = describe(t);
    g.data = {{"window", window},
              {"signed", t.good_signature},
              {"unsigned", t.total - t.good_signature},
              {"signed_off", t.signed_off},
              {"assisted_by_not_trailer", t.assisted_by_not_trailer},
              {"merges", t.merges},
              {"status", g.status}};
    return g;
}

}  // namespace euxis::cli::certification::detail
