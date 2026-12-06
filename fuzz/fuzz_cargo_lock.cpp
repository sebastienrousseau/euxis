/// @file
/// @brief libFuzzer harness for euxis::sca::parse_cargo_lock.
///
/// The parser reads lockfiles from the repositories euxis scans, so its
/// input is untrusted. Any input must return a manifest or a ParseError:
/// never crash, hang, leak or trip ASan/UBSan.
#include "euxis/sca/cargo_lock.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string contents(reinterpret_cast<const char*>(data), size);
    const auto parsed = euxis::sca::parse_cargo_lock(contents);
    static_cast<void>(parsed.has_value());
    return 0;
}
