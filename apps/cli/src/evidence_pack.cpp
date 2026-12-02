// SPDX-License-Identifier: AGPL-3.0-only
#include "euxis/cli/evidence_pack.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <string_view>

namespace euxis::cli {
namespace {

constexpr std::size_t kBlock = 512;
constexpr std::size_t kMaxStored = 65535;  // longest stored deflate block

// Octal `value` in the `width`-byte field at `offset`, NUL-terminated.
void put_octal(std::string& header, std::size_t offset, std::size_t width, std::uint64_t value) {
    header.replace(offset, width - 1, std::format("{:0{}o}", value, width - 1));
}

// A ustar header: mode 0644, owner 0:0, mtime 0, regular file.
auto tar_header(const PackFile& file) -> std::string {
    if (file.name.size() >= 100)
        throw std::length_error("evidence pack file name too long: " + file.name);
    std::string header(kBlock, '\0');
    header.replace(0, file.name.size(), file.name);
    put_octal(header, 100, 8, 0644);
    put_octal(header, 108, 8, 0);
    put_octal(header, 116, 8, 0);
    put_octal(header, 124, 12, file.content.size());
    put_octal(header, 136, 12, 0);
    header.replace(148, 8, 8, ' ');  // checksum counts as spaces
    header[156] = '0';
    header.replace(257, 6, "ustar\0", 6);
    header.replace(263, 2, "00");
    unsigned sum = 0;
    for (const unsigned char c : header)
        sum += c;
    header.replace(148, 6, std::format("{:06o}", sum));
    header[154] = '\0';
    return header;
}

auto tar(const std::vector<PackFile>& files) -> std::string {
    std::string out;
    for (const auto& file : files) {
        out += tar_header(file);
        out += file.content;
        out.append((kBlock - file.content.size() % kBlock) % kBlock, '\0');
    }
    out.append(2 * kBlock, '\0');
    return out;
}

auto crc32(std::string_view data) -> std::uint32_t {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const unsigned char c : data) {
        crc ^= c;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1U) ^ (0xEDB88320U & (0U - (crc & 1U)));
    }
    return ~crc;
}

void put_le(std::string& out, std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i)
        out.push_back(static_cast<char>((value >> (8 * i)) & 0xFFU));
}

// One RFC 1951 stored block: BFINAL, BTYPE 00, LEN, NLEN, the bytes.
void put_stored_block(std::string& out, std::string_view chunk, bool last) {
    const auto len = static_cast<std::uint16_t>(chunk.size());
    out.push_back(last ? '\x01' : '\x00');
    put_le(out, len, 2);
    put_le(out, static_cast<std::uint16_t>(~len), 2);
    out.append(chunk);
}

// RFC 1952 gzip around stored blocks: no compression, so no
// compressor version can change the bytes.
auto gzip_stored(std::string_view data) -> std::string {
    std::string out{"\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\xff", 10};
    std::size_t pos = 0;
    do {
        const auto chunk = data.substr(pos, kMaxStored);
        pos += chunk.size();
        put_stored_block(out, chunk, pos == data.size());
    } while (pos < data.size());
    put_le(out, crc32(data), 4);
    put_le(out, static_cast<std::uint32_t>(data.size()), 4);
    return out;
}

}  // namespace

auto tar_gz(const std::vector<PackFile>& files) -> std::string {
    return gzip_stored(tar(files));
}

}  // namespace euxis::cli
