// SPDX-License-Identifier: AGPL-3.0-only
#include "euxis/cli/ci_outputs.hpp"

#include "euxis/cli/cmd/scan.hpp"
#include "euxis/cli/evidence_pack.hpp"
#include "euxis/cli/verdict_exit.hpp"
#include "euxis/sbom/cyclonedx.hpp"
#include "euxis/sca/scanner.hpp"
#include "euxis/version.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <expected>
#include <fstream>
#include <print>
#include <utility>

namespace euxis::cli {
namespace {

using security::Severity;

constexpr std::array<std::pair<std::string_view, Severity>, 6> kThresholds{{
    {"none", Severity::None},
    {"info", Severity::Info},
    {"low", Severity::Low},
    {"medium", Severity::Medium},
    {"high", Severity::High},
    {"critical", Severity::Critical},
}};

auto threshold_name(Severity severity) -> std::string_view {
    for (const auto& [name, value] : kThresholds)
        if (value == severity)
            return name;
    return "none";
}

// What the run produced, before anything is written.
struct Produced {
    cmd::GateScan scan;
    std::string sarif;
    std::string sbom;
    ExitCode code{ExitCode::Success};
};

auto scan_code(const cmd::GateScan& scan) -> ExitCode {
    if (scan.blocking > 0)
        return ExitCode::BlockingFindings;
    return scan.findings > 0 ? ExitCode::AdvisoryFindings : ExitCode::Success;
}

auto make_sbom(const std::string& target) -> std::expected<std::string, std::string> {
    auto scan = sca::scan_directory(target);
    if (!scan)
        return std::unexpected("SBOM: " + scan.error().message);
    return sbom::to_cyclonedx_1_6(sca::to_sbom_document(*scan, target)).dump(2) + "\n";
}

auto metadata(const RunInfo& run, Severity threshold, const Produced& produced, ExitCode verdict)
    -> std::string {
    const nlohmann::json meta{
        {"tool", "euxis"},
        {"version", EUXIS_VERSION},
        {"command", run.command},
        {"mode", run.mode},
        {"target", run.target.empty() ? "." : run.target},
        {"fail_on", threshold_name(threshold)},
        {"findings", produced.scan.findings},
        {"verdict_exit_code", to_int(verdict)},
        {"exit_code", to_int(produced.code)},
    };
    return meta.dump(2) + "\n";
}

auto write_file(const std::string& path, const std::string& bytes)
    -> std::expected<void, std::string> {
    std::ofstream out{path, std::ios::binary};
    if (out)
        out << bytes;
    out.close();
    if (!out)
        return std::unexpected("cannot write " + path);
    return {};
}

auto write_outputs(const CiOutputs& outputs, const Produced& produced, const std::string& meta)
    -> std::expected<void, std::string> {
    const std::array<std::pair<const std::string*, const std::string*>, 2> plain{{
        {&outputs.sarif, &produced.sarif},
        {&outputs.sbom, &produced.sbom},
    }};
    for (const auto& [path, bytes] : plain) {
        if (path->empty())
            continue;
        if (auto written = write_file(*path, *bytes); !written)
            return written;
    }
    if (outputs.evidence.empty())
        return {};
    return write_file(outputs.evidence, tar_gz({{"findings.sarif", produced.sarif},
                                                {"sbom.cdx.json", produced.sbom},
                                                {"metadata.json", meta}}));
}

// The scan behind --sarif, --evidence and --fail-on, folded into the code.
auto add_scan(Produced& produced, const std::string& target, Severity threshold)
    -> std::expected<void, std::string> {
    auto scan = cmd::run_gate_scan(target, threshold);
    if (!scan)
        return std::unexpected("scan: " + scan.error());
    produced.scan = std::move(*scan);
    produced.sarif = produced.scan.sarif.dump(2) + "\n";
    produced.code = combine_exit_codes(produced.code, scan_code(produced.scan));
    return {};
}

auto add_sbom(Produced& produced, const std::string& target) -> std::expected<void, std::string> {
    auto sbom = make_sbom(target);
    if (!sbom)
        return std::unexpected(sbom.error());
    produced.sbom = std::move(*sbom);
    return {};
}

auto produce(const CiOutputs& outputs, const RunInfo& run, ExitCode verdict)
    -> std::expected<Produced, std::string> {
    const auto threshold = outputs.fail_on.value_or(Severity::High);
    const std::string target = run.target.empty() ? "." : run.target;
    const bool pack = !outputs.evidence.empty();
    Produced produced;
    produced.code = verdict;
    std::expected<void, std::string> step;
    if (!outputs.sarif.empty() || pack || outputs.fail_on)
        step = add_scan(produced, target, threshold);
    if (step && (!outputs.sbom.empty() || pack))
        step = add_sbom(produced, target);
    if (step)
        step = write_outputs(outputs, produced, metadata(run, threshold, produced, verdict));
    if (!step)
        return std::unexpected(step.error());
    return produced;
}

}  // namespace

auto parse_fail_on(std::string_view name) -> std::optional<Severity> {
    for (const auto& [known, value] : kThresholds)
        if (known == name)
            return value;
    return std::nullopt;
}

auto produce_ci_outputs(const CiOutputs& outputs, const RunInfo& run, ExitCode verdict)
    -> ExitCode {
    auto produced = produce(outputs, run, verdict);
    if (!produced) {
        std::println(stderr, "euxis {}: {}", run.command, produced.error());
        return ExitCode::InfraError;
    }
    std::println(stderr, "euxis {}: scan found {} finding(s), {} at or above {}; exit {}",
                 run.command, produced->scan.findings, produced->scan.blocking,
                 threshold_name(outputs.fail_on.value_or(Severity::High)), to_int(produced->code));
    return produced->code;
}

}  // namespace euxis::cli
