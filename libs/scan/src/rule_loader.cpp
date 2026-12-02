#include "euxis/scan/rule_loader.hpp"

#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <yaml-cpp/yaml.h>

namespace euxis::scan {

namespace {

/// Extract a scalar field; returns the YAML value as std::string
/// or an empty string when the field is missing or non-scalar.
auto scalar_or_empty(const YAML::Node& node, const std::string& key)
    -> std::string {
    if (!node || !node.IsMap() || !node[key]) return {};
    try {
        return node[key].as<std::string>();
    } catch (...) {
        return {};
    }
}

/// A rule that cannot be honoured, at the YAML line of `at`. Thrown
/// while building one rule and turned into a LoadError by the loader.
struct RuleError : std::runtime_error {
    int line;
    RuleError(const std::string& message, const YAML::Node& at)
        : std::runtime_error(message), line(at ? static_cast<int>(at.Mark().line) + 1 : 0) {}
    RuleError(const std::string& message, int at_line)
        : std::runtime_error(message), line(at_line) {}
};

auto build_pattern_from_node(const YAML::Node& node) -> Pattern;

/// `pattern: <text>`: a non-empty scalar.
auto literal(const YAML::Node& node) -> Pattern {
    if (!node.IsScalar())
        throw RuleError("`pattern` must be text", node);
    Pattern p;
    p.kind = PatternKind::Literal;
    p.text = node.as<std::string>();
    if (p.text.empty())
        throw RuleError("`pattern` is empty", node);
    return p;
}

/// `patterns:` / `pattern-either:`: a non-empty list of patterns.
auto pattern_list(PatternKind kind, const YAML::Node& seq, const char* key) -> Pattern {
    if (!seq.IsSequence() || seq.size() == 0)
        throw RuleError(std::string{"`"} + key + "` must be a non-empty list", seq);
    Pattern p;
    p.kind = kind;
    for (const auto& entry : seq)
        p.children.push_back(build_pattern_from_node(entry));
    return p;
}

/// `pattern-not:` / `pattern-inside:` around one child pattern.
auto wrap_unary(PatternKind kind, const YAML::Node& child_node) -> Pattern {
    Pattern p;
    p.kind = kind;
    p.children.push_back(build_pattern_from_node(child_node));
    return p;
}

/// The engine cannot evaluate metavariable refinements, so a rule that
/// uses one would match more than its author meant: refuse it.
void reject_unsupported(const YAML::Node& node) {
    for (const char* key :
         {"metavariable-pattern", "metavariable-regex", "metavariable-comparison"})
        if (node[key])
            throw RuleError(std::string{"`"} + key + "` is not supported", node[key]);
}

/// A mapping holding one pattern key, at rule level or nested.
auto keyed_pattern(const YAML::Node& node) -> Pattern {
    reject_unsupported(node);
    if (node["pattern-either"])
        return pattern_list(PatternKind::Alternation, node["pattern-either"], "pattern-either");
    if (node["patterns"])
        return pattern_list(PatternKind::Composite, node["patterns"], "patterns");
    if (node["pattern-not"])
        return wrap_unary(PatternKind::Negation, node["pattern-not"]);
    if (node["pattern-inside"])
        return wrap_unary(PatternKind::Inside, node["pattern-inside"]);
    if (node["pattern"])
        return literal(node["pattern"]);
    throw RuleError("no pattern (pattern, patterns, pattern-either, pattern-not or pattern-inside)",
                    node);
}

auto build_pattern_from_node(const YAML::Node& node) -> Pattern {
    if (node.IsScalar())
        return literal(node);
    if (!node.IsMap())
        throw RuleError("a pattern must be text or a mapping", node);
    return keyed_pattern(node);
}

/// Pull `cwe` from metadata, accepting either a scalar or a list.
auto extract_first_cwe(const YAML::Node& metadata) -> std::optional<std::string> {
    if (!metadata || !metadata.IsMap()) return std::nullopt;
    auto cwe_node = metadata["cwe"];
    if (!cwe_node) return std::nullopt;
    try {
        if (cwe_node.IsScalar()) return cwe_node.as<std::string>();
        if (cwe_node.IsSequence() && cwe_node.size() > 0) {
            return cwe_node[0].as<std::string>();
        }
    } catch (...) {
        (void)0;  // malformed cwe node — return nullopt
    }
    return std::nullopt;
}

/// Pull `owasp` from metadata, accepting either a scalar or a list.
auto extract_first_owasp(const YAML::Node& metadata)
    -> std::optional<euxis::security::OwaspCategory> {
    if (!metadata || !metadata.IsMap()) return std::nullopt;
    auto owasp_node = metadata["owasp"];
    if (!owasp_node) return std::nullopt;
    try {
        if (owasp_node.IsScalar()) {
            return parse_owasp_token(owasp_node.as<std::string>());
        }
        if (owasp_node.IsSequence() && owasp_node.size() > 0) {
            return parse_owasp_token(owasp_node[0].as<std::string>());
        }
    } catch (...) {
        (void)0;  // malformed owasp node — return nullopt
    }
    return std::nullopt;
}

auto extract_references(const YAML::Node& metadata) -> std::vector<std::string> {
    std::vector<std::string> out;
    if (!metadata || !metadata.IsMap()) return out;
    auto refs = metadata["references"];
    if (!refs) return out;
    try {
        if (refs.IsScalar()) {
            out.push_back(refs.as<std::string>());
        } else if (refs.IsSequence()) {
            for (const auto& r : refs) {
                if (r.IsScalar()) out.push_back(r.as<std::string>());
            }
        }
    } catch (...) {
        (void)0;  // malformed refs node — return out as-is
    }
    return out;
}

auto extract_languages(const YAML::Node& rule_node)
    -> std::vector<euxis::parse::Language> {
    std::vector<euxis::parse::Language> out;
    auto langs = rule_node["languages"];
    if (!langs)
        return out;
    if (!langs.IsSequence())
        throw RuleError("`languages` must be a list", langs);
    for (const auto& l : langs) {
        const auto token = l.IsScalar() ? l.as<std::string>() : std::string{};
        auto resolved = parse_language_token(token);
        if (!resolved)
            throw RuleError("unknown language '" + token + "'", l);
        out.push_back(*resolved);
    }
    return out;
}

auto build_rule(const YAML::Node& rule_node) -> Rule {
    if (!rule_node || !rule_node.IsMap())
        throw RuleError("rule entry is not a YAML map", rule_node);
    Rule r;
    r.id      = scalar_or_empty(rule_node, "id");
    r.message = scalar_or_empty(rule_node, "message");
    if (r.id.empty())
        throw RuleError("rule missing required `id`", rule_node);
    if (r.message.empty())
        throw RuleError("rule missing required `message`", rule_node);
    try {
        auto sev = parse_severity(scalar_or_empty(rule_node, "severity"));
        r.severity = sev.value_or(RuleSeverity::Warning);
        r.languages = extract_languages(rule_node);
        r.pattern = keyed_pattern(rule_node);
    } catch (const RuleError& e) {
        throw RuleError("rule '" + r.id + "': " + e.what(), e.line);
    }
    auto metadata = rule_node["metadata"];
    r.metadata.primary_cwe   = extract_first_cwe(metadata);
    r.metadata.primary_owasp = extract_first_owasp(metadata);
    r.metadata.references    = extract_references(metadata);
    return r;
}

// Every rule of `rules_node` into `pack`; the first that cannot be
// honoured is the error, with its index and line.
auto add_rules(const YAML::Node& rules_node, RulePack& pack) -> std::expected<void, LoadError> {
    pack.rules.reserve(rules_node.size());
    int idx = 0;
    for (const auto& entry : rules_node) {
        const auto where = "rules[" + std::to_string(idx++) + "]: ";
        try {
            pack.rules.push_back(build_rule(entry));
        } catch (const RuleError& e) {
            return std::unexpected(
                LoadError{.message = where + e.what(), .file = {}, .line = e.line});
        } catch (const YAML::Exception& e) {
            return std::unexpected(LoadError{.message = where + e.what(),
                                             .file = {},
                                             .line = static_cast<int>(e.mark.line + 1)});
        }
    }
    return {};
}

} // namespace

auto load_rules_yaml(std::string_view yaml, std::string name)
    -> std::expected<RulePack, LoadError> {
    RulePack pack;
    pack.name = std::move(name);

    YAML::Node root;
    try {
        root = YAML::Load(std::string{yaml});
    } catch (const YAML::Exception& e) {
        return std::unexpected(LoadError{
            .message = std::string{"YAML parse error: "} + e.what(),
            .file    = {},
            .line    = static_cast<int>(e.mark.line + 1),
        });
    }

    if (!root || !root.IsMap()) {
        return std::unexpected(LoadError{
            .message = "rule pack root is not a YAML mapping",
            .file    = {},
        });
    }
    auto rules_node = root["rules"];
    if (!rules_node || !rules_node.IsSequence()) {
        return std::unexpected(LoadError{
            .message = "rule pack missing top-level `rules:` sequence",
            .file    = {},
        });
    }

    if (auto added = add_rules(rules_node, pack); !added)
        return std::unexpected(added.error());
    return pack;
}

auto describe(const LoadError& error) -> std::string {
    std::string out = error.file.string();
    if (error.line > 0)
        out += ":" + std::to_string(error.line);
    return out.empty() ? error.message : out + ": " + error.message;
}

auto load_rules_file(const std::filesystem::path& path)
    -> std::expected<RulePack, LoadError> {
    std::ifstream f(path);
    if (!f.is_open()) {
        return std::unexpected(LoadError{
            .message = "cannot open rule file",
            .file    = path,
        });
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    auto loaded = load_rules_yaml(ss.str(), path.filename().string());
    if (!loaded) {
        auto err = loaded.error();
        err.file = path;
        return std::unexpected(std::move(err));
    }
    return loaded;
}

} // namespace euxis::scan
