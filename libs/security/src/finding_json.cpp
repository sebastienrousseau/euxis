// SPDX-License-Identifier: AGPL-3.0-only
#include "euxis/security/finding_json.hpp"

#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace euxis::security {
namespace {

using json = nlohmann::json;

auto location_json(const SourceLocation& l) -> json {
    return {
        {"path", l.path},         {"start_line", l.start_line}, {"start_column", l.start_column},
        {"end_line", l.end_line}, {"end_column", l.end_column}, {"snippet", l.snippet}};
}

auto location_from(const json& j) -> SourceLocation {
    return {j.at("path").get<std::string>(), j.at("start_line").get<int>(),
            j.at("start_column").get<int>(), j.at("end_line").get<int>(),
            j.at("end_column").get<int>(),   j.at("snippet").get<std::string>()};
}

// An enum stored as its number, which must be at most `max`.
template <typename E>
auto enum_from(const json& j, const char* key, E max) -> E {
    const auto value = j.at(key).get<int>();
    if (value < 0 || value > static_cast<int>(max))
        throw std::out_of_range(std::string{key} + " out of range");
    return static_cast<E>(value);
}

auto fix_json(const FixSuggestion& fix) -> json {
    return {{"description", fix.description},
            {"replacement_text", fix.replacement_text},
            {"replacement_range", location_json(fix.replacement_range)},
            {"deterministic", fix.deterministic}};
}

auto fix_from(const json& j) -> FixSuggestion {
    return {j.at("description").get<std::string>(), j.at("replacement_text").get<std::string>(),
            location_from(j.at("replacement_range")), j.at("deterministic").get<bool>()};
}

auto vote_json(const Finding::EnsembleVote& vote) -> json {
    return {{"provider", vote.provider},
            {"true_positive", vote.true_positive},
            {"confidence", vote.confidence}};
}

auto vote_from(const json& j) -> Finding::EnsembleVote {
    return {j.at("provider").get<std::string>(), j.at("true_positive").get<bool>(),
            j.at("confidence").get<float>()};
}

auto cwe_json(const std::optional<CweRef>& cwe) -> json {
    if (!cwe)
        return nullptr;
    return {{"id", cwe->id},
            {"short_name", cwe->short_name},
            {"in_top_25_2025", cwe->in_top_25_2025},
            {"top_25_rank", cwe->top_25_rank}};
}

auto cwe_from(const json& j) -> std::optional<CweRef> {
    if (j.is_null())
        return std::nullopt;
    return CweRef{j.at("id").get<std::string>(), j.at("short_name").get<std::string>(),
                  j.at("in_top_25_2025").get<bool>(), j.at("top_25_rank").get<int>()};
}

template <typename T, typename F>
auto array_json(const std::vector<T>& items, F convert) -> json {
    json out = json::array();
    for (const auto& item : items)
        out.push_back(convert(item));
    return out;
}

template <typename T, typename F>
auto array_from(const json& j, F convert) -> std::vector<T> {
    std::vector<T> out;
    for (const auto& item : j)
        out.push_back(convert(item));
    return out;
}

auto epoch_ms(std::chrono::system_clock::time_point t) -> std::int64_t {
    return std::chrono::duration_cast<std::chrono::milliseconds>(t.time_since_epoch()).count();
}

void read_classification(const json& j, Finding& f) {
    f.severity = enum_from(j, "severity", Severity::Critical);
    f.confidence = enum_from(j, "confidence", Confidence::Verified);
    f.source = enum_from(j, "source", RuleSource::SlopsquattingGuard);
    f.owasp = enum_from(j, "owasp", OwaspCategory::A10_MishandlingExceptionalConditions);
    f.quantum = enum_from(j, "quantum", QuantumDeprecation::NonHybridSigMlDsa);
    f.cwe = cwe_from(j.at("cwe"));
}

void read_locations(const json& j, Finding& f) {
    f.primary_location = location_from(j.at("primary_location"));
    f.related_locations = array_from<SourceLocation>(j.at("related_locations"), location_from);
    f.fixes = array_from<FixSuggestion>(j.at("fixes"), fix_from);
}

}  // namespace

auto to_json(const Finding& f) -> json {
    return {{"stable_fingerprint", f.stable_fingerprint},
            {"rule_id", f.rule_id},
            {"message", f.message},
            {"severity", static_cast<int>(f.severity)},
            {"confidence", static_cast<int>(f.confidence)},
            {"source", static_cast<int>(f.source)},
            {"primary_location", location_json(f.primary_location)},
            {"related_locations", array_json(f.related_locations, location_json)},
            {"cwe", cwe_json(f.cwe)},
            {"owasp", static_cast<int>(f.owasp)},
            {"quantum", static_cast<int>(f.quantum)},
            {"compliance_taxa", f.compliance_taxa},
            {"fixes", array_json(f.fixes, fix_json)},
            {"ensemble_votes", array_json(f.ensemble_votes, vote_json)},
            {"produced_at_ms", epoch_ms(f.produced_at)}};
}

auto finding_from_json(const json& j) -> std::expected<Finding, std::string> {
    try {
        Finding f;
        f.stable_fingerprint = j.at("stable_fingerprint").get<std::string>();
        f.rule_id = j.at("rule_id").get<std::string>();
        f.message = j.at("message").get<std::string>();
        read_classification(j, f);
        read_locations(j, f);
        f.compliance_taxa = j.at("compliance_taxa").get<std::vector<std::string>>();
        f.ensemble_votes = array_from<Finding::EnsembleVote>(j.at("ensemble_votes"), vote_from);
        f.produced_at = std::chrono::system_clock::time_point{
            std::chrono::milliseconds{j.at("produced_at_ms").get<std::int64_t>()}};
        return f;
    } catch (const std::exception& e) {
        return std::unexpected(std::string{"not a finding: "} + e.what());
    }
}

}  // namespace euxis::security
