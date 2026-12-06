/// @file
/// @brief libFuzzer harness for euxis::sbom::parse_purl.
///
/// purls come from scanned manifests and SBOMs, so the input is
/// untrusted. Any input must parse or return a PurlError, and anything
/// that parses must survive a round trip: to_string() parses again to
/// the same purl.
#include "euxis/sbom/purl.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string text(reinterpret_cast<const char*>(data), size);
    const auto first = euxis::sbom::parse_purl(text);
    if (!first) {
        return 0;
    }
    const auto again = euxis::sbom::parse_purl(first->to_string());
    if (!again || again->type != first->type || again->ns != first->ns ||
        again->name != first->name || again->version != first->version ||
        again->qualifiers != first->qualifiers || again->subpath != first->subpath) {
        std::abort();  // round trip changed or rejected the purl
    }
    return 0;
}
