// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief `euxis scan --help`.

#include "euxis/cli/cmd/scan.hpp"

#include <print>

namespace euxis::cli::cmd {

void print_scan_help() {
    std::println("Usage: euxis scan [target] --rules=<path> [options]");
    std::println("");
    std::println("Applies OpenGrep / Semgrep-format YAML rule packs to the");
    std::println("target directory (default: cwd). Walks the tree, parses each");
    std::println("supported file, projects the AST to a Code Property Graph, and");
    std::println("runs each rule's pattern against every node's source bytes.");
    std::println("");
    std::println("Options:");
    std::println("  --rules=<path>       YAML rule pack (repeatable; optional if --taint is on)");
    std::println("  --taint              Run the forward-DDG taint analyzer (default: on)");
    std::println("  --no-taint           Disable the taint analyzer");
    std::println("  --reach              Annotate findings with reachability taxa (default: on)");
    std::println("  --no-reach           Disable reachability annotation");
    std::println("  --ensemble           Run libs/ensemble multi-verifier quorum (default: off)");
    std::println("  --no-ensemble        (explicit) disable ensemble");
    std::println("  --cache              Use the incremental scan cache (default: on)");
    std::println("  --no-cache           Disable the cache (every file re-parsed)");
    std::println("  --cache-db=<path>    Override the cache database location");
    std::println(
        "  --parallel           Scan files in parallel across worker threads (default: on)");
    std::println("  --no-parallel        Disable parallelism (single-threaded scan)");
    std::println("  --sarif=<path>       SARIF 2.1.0 output (default: euxis-scan.sarif.json)");
    std::println("  --no-sarif           Skip SARIF emission (text summary only)");
    std::println("  --language=<lang>    Restrict to one language (c, cpp, rust, ...)");
    std::println("  --fail-on=<sev>      Severity threshold for blocking exit code 3");
    std::println(
        "                       (critical | high | medium | low | info | none; default: high)");
    std::println("  --max-files=<n>      Cap on files scanned (default: 10000)");
    std::println(
        "  --max-file-bytes=<n> Skip larger files, with a warning (default: 4194304, 4 MiB)");
    std::println("  --quiet              Print only the summary line");
    std::println("");
    std::println("Exit codes:");
    std::println("  0  no findings at or above --fail-on");
    std::println("  1  infra error");
    std::println("  2  advisory findings (below --fail-on)");
    std::println("  3  blocking findings (at or above --fail-on)");
}

}  // namespace euxis::cli::cmd
