#include "euxis/sca/npm_lock.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace euxis::sca {

namespace {

/// Convert the `node_modules/...` path segment from package-lock.json
/// v3 into a (namespace, name) pair compatible with purl semantics.
///
///   "node_modules/lodash"                       -> ("",       "lodash")
///   "node_modules/@babel/core"                  -> ("@babel", "core")
///   "node_modules/x/node_modules/y"             -> ("",       "y")
///   "node_modules/x/node_modules/@scope/y"      -> ("@scope", "y")
struct NameParts {
    std::string ns;
    std::string name;
};

auto split_package_path(std::string_view path) -> NameParts {
    // Take the segment after the LAST "node_modules/" prefix, since
    // package-lock.json paths nest for dependency dedup.
    constexpr std::string_view marker = "node_modules/";
    auto pos = path.rfind(marker);
    if (pos == std::string_view::npos) return {};
    std::string_view rest = path.substr(pos + marker.size());

    if (rest.empty()) return {};
    if (rest.front() == '@') {
        auto slash = rest.find('/');
        if (slash == std::string_view::npos) return {std::string{rest}, ""};
        return {std::string{rest.substr(0, slash)},
                std::string{rest.substr(slash + 1)}};
    }
    return {"", std::string{rest}};
}

/// Best-effort integrity → euxis::sbom::Hash conversion.
/// npm `integrity` strings look like "sha512-..." or
/// "sha256-..." with base64 (NOT hex). We preserve the raw string
/// verbatim under the matching alg and set the digest as-is so
/// downstream callers can decide what to do; CycloneDX accepts hex
/// only, so the emitter will skip non-hex entries via
/// is_valid_hash().
auto parse_integrity(std::string_view integrity)
    -> std::optional<euxis::sbom::Hash> {
    auto dash = integrity.find('-');
    if (dash == std::string_view::npos) return std::nullopt;
    auto alg_str = integrity.substr(0, dash);
    auto digest  = integrity.substr(dash + 1);

    euxis::sbom::Hash h;
    h.value = std::string{digest};
    // Unknown algorithms default to Sha256 (same as the explicit
    // "sha256" branch). Kept as a separate else to document the
    // fallback intent.
    // NOLINTBEGIN(bugprone-branch-clone)
    if      (alg_str == "sha256") h.algorithm = euxis::sbom::HashAlgorithm::Sha256;
    else if (alg_str == "sha384") h.algorithm = euxis::sbom::HashAlgorithm::Sha384;
    else if (alg_str == "sha512") h.algorithm = euxis::sbom::HashAlgorithm::Sha512;
    else if (alg_str == "md5")    h.algorithm = euxis::sbom::HashAlgorithm::Md5;
    else                          h.algorithm = euxis::sbom::HashAlgorithm::Sha256;
    // NOLINTEND(bugprone-branch-clone)
    return h;
}

using Json = nlohmann::json;

auto fail(std::string message, const std::filesystem::path& source) -> std::unexpected<ParseError> {
    return std::unexpected(ParseError{.message = std::move(message), .file = source});
}

auto contains(const std::vector<std::string>& names, const std::string& name) -> bool {
    return std::find(names.begin(), names.end(), name) != names.end();
}

/// Keys of the object member `key`, or none when it is absent or not an object.
auto object_keys(const Json& obj, const char* key) -> std::vector<std::string> {
    std::vector<std::string> keys;
    auto it = obj.find(key);
    if (it == obj.end() || !it->is_object())
        return keys;
    for (const auto& [k, _] : it->items())
        keys.push_back(k);
    return keys;
}

/// The root package's direct dependencies, to mark direct vs transitive
/// and dev-only entries.
struct RootDeps {
    std::vector<std::string> prod;
    std::vector<std::string> dev;
};

/// Reads the root package (key "") into `out.root`.
auto read_root_package(const Json& root, const Json& packages, ParsedManifest& out) -> RootDeps {
    RootDeps deps;
    auto it = packages.find("");
    if (it == packages.end() || !it->is_object())
        return deps;
    ManifestEntry entry;
    entry.name = it->value("name", root.value("name", std::string{}));
    entry.version = it->value("version", root.value("version", std::string{}));
    entry.is_direct = true;
    out.root = entry;
    deps.prod = object_keys(*it, "dependencies");
    deps.dev = object_keys(*it, "devDependencies");
    return deps;
}

auto read_package(const NameParts& parts, const Json& body, const RootDeps& deps) -> ManifestEntry {
    ManifestEntry e;
    e.ns = parts.ns;
    e.name = parts.name;
    e.version = body.value("version", std::string{});
    if (auto integ = body.find("integrity"); integ != body.end() && integ->is_string()) {
        e.hash = parse_integrity(integ->get<std::string>());
    }
    e.source = body.value("resolved", std::string{});
    const auto full = parts.ns.empty() ? parts.name : parts.ns + "/" + parts.name;
    const bool direct_dev = contains(deps.dev, full);
    e.is_dev = body.value("dev", false) || direct_dev;
    e.is_direct = contains(deps.prod, full) || direct_dev;
    e.depends_on = object_keys(body, "dependencies");
    return e;
}

/// Every package but the root (key "") into `entries`.
void read_packages(const Json& packages, const RootDeps& deps,
                   std::vector<ManifestEntry>& entries) {
    for (const auto& [path, body] : packages.items()) {
        if (path.empty() || !body.is_object())
            continue;
        auto parts = split_package_path(path);
        if (parts.name.empty()) continue;
        entries.push_back(read_package(parts, body, deps));
    }
}

/// lockfileVersion is 2 or 3. Read only as an integer: value<int>()
/// converted any number, and a float outside int's range is undefined
/// behaviour (found by fuzz/fuzz_npm_lock under UBSan).
auto is_supported_version(const Json& root) -> bool {
    const auto version = root.find("lockfileVersion");
    if (version == root.end() || !version->is_number_integer())
        return false;
    return *version == 2 || *version == 3;
}

/// Everything after JSON parsing. `value()` throws json::type_error when
/// a member has another type than expected; the caller turns that into
/// a ParseError.
auto read_lockfile(const Json& root, const std::filesystem::path& source)
    -> std::expected<ParsedManifest, ParseError> {
    if (!root.is_object())
        return fail("Top-level JSON value is not an object", source);
    if (!is_supported_version(root)) {
        const auto version = root.find("lockfileVersion");
        const auto got = version == root.end() ? std::string{"none"} : version->dump();
        return fail("Only lockfileVersion 2/3 are supported (got " + got + ")", source);
    }
    auto packages = root.find("packages");
    if (packages == root.end() || !packages->is_object()) {
        return fail("Missing or non-object `packages` member", source);
    }
    ParsedManifest out;
    out.ecosystem = Ecosystem::Npm;
    out.source_file = source;
    read_packages(*packages, read_root_package(root, *packages, out), out.entries);
    if (out.entries.empty() && !out.root) {
        return fail("No packages found in package-lock.json", source);
    }
    return out;
}

}  // namespace

auto parse_npm_lock(const std::string& contents, const std::filesystem::path& source)
    -> std::expected<ParsedManifest, ParseError> {
    Json root;
    try {
        root = Json::parse(contents);
    } catch (
        const Json::exception& e) {  // parse_error, and out_of_range for a number that overflows
        return fail(std::string{"JSON parse: "} + e.what(), source);
    }
    try {
        return read_lockfile(root, source);
    } catch (const Json::exception& e) {  // a member of an unexpected type
        return fail(std::string{"Unexpected JSON shape: "} + e.what(), source);
    }
}

auto parse_npm_lock_file(const std::filesystem::path& path)
    -> std::expected<ParsedManifest, ParseError> {
    std::ifstream f(path);
    if (!f.is_open()) {
        return std::unexpected(ParseError{
            .message = "Cannot open file",
            .file = path,
        });
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    return parse_npm_lock(ss.str(), path);
}

} // namespace euxis::sca
