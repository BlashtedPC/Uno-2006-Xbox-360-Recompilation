#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

// Paths as UTF-8: path.string() throws on Windows for names outside the code page.
#ifndef UNO_PATH_UTF8
#define UNO_PATH_UTF8
inline std::string PathUtf8(const std::filesystem::path& p) {
  const auto u = p.u8string();
  return std::string(u.begin(), u.end());
}
#endif

namespace uno_stfs {
namespace fs = std::filesystem;

inline constexpr uint32_t kEoc = 0xFFFFFF;
inline constexpr uint32_t kBlockSize = 0x1000;
inline constexpr uint64_t kMaxPackageBytes = 512ull * 1024 * 1024;

inline uint16_t Be16(const uint8_t* p) {
    return static_cast<uint16_t>((p[0] << 8) | p[1]);
}

inline uint32_t Be32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
           (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

inline uint16_t Le16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

inline uint32_t U24Le(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16);
}

struct Entry {
    std::string name;
    fs::path path;
    uint32_t start_block = 0;
    uint32_t block_count = 0;
    uint32_t size = 0;
    uint16_t parent = 0xFFFF;
    bool directory = false;
};

class StfsReader {
public:
    // A valid package can have an empty display name. The primary name slot is UTF-16BE.
    static std::optional<std::u16string> MarketplaceDisplayName(const fs::path& package,
                                                                uint32_t title_id) {
        std::ifstream in(package, std::ios::binary | std::ios::ate);
        const auto length = in.tellg();
        if (length < 0x400 || static_cast<uint64_t>(length) > kMaxPackageBytes)
            return std::nullopt;
        std::array<uint8_t, 0x3AD> header{};
        in.seekg(0);
        if (!in.read(reinterpret_cast<char*>(header.data()), header.size()) ||
            !IsMarketplaceHeader(header.data(), static_cast<uint64_t>(length), title_id))
            return std::nullopt;

        constexpr std::streamoff kDisplayNameOffset = 0x411;
        std::array<uint8_t, 0x100> encoded{};
        if (Be32(header.data() + 0x340) < kDisplayNameOffset + encoded.size())
            return std::u16string{};
        in.seekg(kDisplayNameOffset);
        if (!in.read(reinterpret_cast<char*>(encoded.data()), encoded.size()))
            return std::u16string{};
        std::u16string name;
        for (size_t offset = 0; offset < encoded.size(); offset += 2) {
            const auto ch = Be16(encoded.data() + offset);
            if (!ch) break;
            if (ch < 0x20 || ch == 0x7F) return std::u16string{};
            name.push_back(static_cast<char16_t>(ch));
        }
        return name;
    }

    explicit StfsReader(const fs::path& package, bool verbose = true) {
        std::ifstream in(package, std::ios::binary | std::ios::ate);
        if (!in) throw std::runtime_error("Cannot open package.");

        const auto length = in.tellg();
        if (length < 0x400) throw std::runtime_error("Package is too small.");
        if (static_cast<uint64_t>(length) > kMaxPackageBytes)
            throw std::runtime_error("Package exceeds the 512 MiB safety limit.");

        data.resize(static_cast<size_t>(length));
        in.seekg(0);
        if (!in.read(reinterpret_cast<char*>(data.data()), length))
            throw std::runtime_error("Could not read complete package.");

        const std::string magic(reinterpret_cast<const char*>(data.data()), 4);
        if (magic != "LIVE" && magic != "PIRS" && magic != "CON ")
            throw std::runtime_error("Unrecognized STFS package signature: " + magic);

        header_size = Be32(At(0x340, 4));
        if (Be32(At(0x3A9, 4)) != 0)
            throw std::runtime_error("Package is not an STFS volume.");

        const uint8_t flags = *At(0x37B, 1);
        blocks_per_hash_table = (flags & 1) ? 1 : 2;

        if (header_size > data.size())
            throw std::runtime_error("Header size exceeds package length.");

        if (verbose) std::cout << "Signature: " << magic << "\n"
                  << "Header size: 0x" << std::hex << header_size << std::dec << "\n"
                  << "Hash-table blocks per level: " << blocks_per_hash_table << "\n";
    }

    bool IsMarketplacePackage(uint32_t title_id) const {
        return IsMarketplaceHeader(data.data(), data.size(), title_id);
    }

    bool IsTitleUpdatePackage(uint32_t title_id) const {
        return Be32(At(0x344, 4)) == 0x000B0000 && Be32(At(0x360, 4)) == title_id;
    }

    // Say what was picked instead, so the player knows which file to change.
    std::string TitleUpdateProblem(uint32_t title_id) const {
        const std::string ask = " Select the UNO Title Update 5 package for the update input.";
        if (Be32(At(0x360, 4)) != title_id)
            return "The file chosen as the update belongs to another game." + ask;
        switch (Be32(At(0x344, 4))) {
            case 0x000D0000: return "The file chosen as the update is the UNO game itself." + ask;
            case 0x00000002: return "The file chosen as the update is UNO downloadable content." + ask;
            default: return "The file chosen as the update is not a title update." + ask;
        }
    }

    std::string_view PackageBytes() const {
        return {reinterpret_cast<const char*>(data.data()), data.size()};
    }

    std::vector<Entry> ListEntries() {
        const uint8_t* descriptor = At(0x379, 8);
        const uint16_t table_count = Le16(descriptor + 3);
        uint32_t table_block = U24Le(descriptor + 5);

        if (table_count == 0 || table_count > 4096)
            throw std::runtime_error("Invalid file-table block count.");

        std::vector<Entry> entries;
        std::unordered_set<uint32_t> table_chain;

        for (uint32_t t = 0; t < table_count; ++t) {
            if (table_block == kEoc || !table_chain.insert(table_block).second)
                throw std::runtime_error("Invalid or cyclic file-table chain.");

            const uint8_t* table = At(BlockToOffset(table_block), kBlockSize);

            for (unsigned i = 0; i < 64; ++i) {
                const uint8_t* raw = table + i * 0x40;
                if (raw[0] == 0) break;

                const uint8_t flags = raw[0x28];
                const uint8_t name_length = flags & 0x3F;
                if (name_length == 0 || name_length > 40)
                    throw std::runtime_error("Invalid STFS entry name length.");

                Entry e;
                e.name.assign(reinterpret_cast<const char*>(raw), name_length);
                e.directory = (flags & 0x80) != 0;
                e.block_count = U24Le(raw + 0x29);
                e.start_block = U24Le(raw + 0x2F);
                e.parent = Be16(raw + 0x32);
                e.size = Be32(raw + 0x34);

                if (e.name == "." || e.name == ".." ||
                    e.name.find('/') != std::string::npos ||
                    e.name.find('\\') != std::string::npos ||
                    e.name.find(':') != std::string::npos)
                    throw std::runtime_error("Unsafe path component in package.");

                fs::path relative(e.name);
                if (relative.is_absolute() || relative.has_root_path())
                    throw std::runtime_error("Absolute path found in package.");

                if (e.parent != 0xFFFF) {
                    if (e.parent >= entries.size() || !entries[e.parent].directory)
                        throw std::runtime_error("Invalid parent directory index.");
                    e.path = entries[e.parent].path / relative;
                } else {
                    e.path = relative;
                }

                if (!e.directory) {
                    const uint64_t expected =
                        (uint64_t(e.size) + kBlockSize - 1) / kBlockSize;
                    if (expected != e.block_count)
                        throw std::runtime_error("File block count does not match file size: " + e.name);
                }

                entries.push_back(std::move(e));
            }

            if (t + 1 < table_count) {
                table_block = NextBlock(table_block);
                if (table_block == kEoc)
                    throw std::runtime_error("File-table chain ended prematurely.");
            }
        }

        return entries;
    }

    void Extract(const std::vector<Entry>& entries, const fs::path& output) {
        fs::create_directories(output);

        size_t files_written = 0;
        uint64_t bytes_written = 0;

        for (const auto& e : entries) {
            const fs::path destination = output / e.path;

            if (e.directory) {
                fs::create_directories(destination);
                continue;
            }

            fs::create_directories(destination.parent_path());
            std::ofstream out(destination, std::ios::binary | std::ios::trunc);
            if (!out) throw std::runtime_error("Cannot create output file: " + PathUtf8(destination));

            uint32_t block = e.start_block;
            uint64_t remaining = e.size;
            std::unordered_set<uint32_t> visited;

            for (uint32_t n = 0; n < e.block_count; ++n) {
                if (block == kEoc || !visited.insert(block).second)
                    throw std::runtime_error("Premature end or cycle in file chain: " + e.name);

                const uint32_t amount =
                    static_cast<uint32_t>(std::min<uint64_t>(kBlockSize, remaining));
                const uint8_t* bytes = At(BlockToOffset(block), amount);

                out.write(reinterpret_cast<const char*>(bytes), amount);
                if (!out) throw std::runtime_error("Write failed: " + e.name);

                remaining -= amount;
                bytes_written += amount;

                if (n + 1 < e.block_count) {
                    block = NextBlock(block);
                    if (block == kEoc)
                        throw std::runtime_error("File chain ended before declared length: " + e.name);
                }
            }

            if (remaining != 0)
                throw std::runtime_error("File extraction was incomplete: " + e.name);

            out.close();
            if (!out) throw std::runtime_error("Could not finish writing: " + e.name);

            ++files_written;
            std::cout << "Extracted: " << PathUtf8(e.path)
                      << " (" << e.size << " bytes)\n";
        }

        std::cout << "\nExtraction complete.\n"
                  << "Files: " << files_written << "\n"
                  << "Bytes: " << bytes_written << "\n";
    }

private:
    static bool IsMarketplaceHeader(const uint8_t* header, uint64_t length, uint32_t title_id) {
        const std::string_view magic(reinterpret_cast<const char*>(header), 4);
        const uint32_t header_size = Be32(header + 0x340);
        return (magic == "LIVE" || magic == "PIRS" || magic == "CON ") &&
               header_size >= 0x3AD && header_size <= length &&
               Be32(header + 0x344) == 2 && Be32(header + 0x360) == title_id &&
               Be32(header + 0x3A9) == 0;
    }

    const uint8_t* At(uint64_t offset, uint64_t length) const {
        if (offset > data.size() || length > data.size() - offset)
            throw std::runtime_error("Package offset is outside file bounds.");
        return data.data() + offset;
    }

    uint64_t RoundUp(uint64_t value, uint64_t alignment) const {
        return (value + alignment - 1) & ~(alignment - 1);
    }

    uint64_t BlockToOffset(uint32_t index) const {
        uint64_t block = index;
        uint64_t base = 170;

        for (int i = 0; i < 3; ++i) {
            block += ((uint64_t(index) + base) / base) * blocks_per_hash_table;
            if (index < base) break;
            base *= 170;
        }

        return RoundUp(header_size, kBlockSize) + (block << 12);
    }

    uint32_t HashBlockNumber(uint32_t index, int level) const {
        const uint32_t step0 = 170 + blocks_per_hash_table;
        const uint32_t step1 = 28900 + (170 + 1) * blocks_per_hash_table;

        if (level == 0) {
            if (index < 170) return 0;
            uint32_t block = (index / 170) * step0;
            block += ((index / 28900) + 1) * blocks_per_hash_table;
            if (index < 28900) return block;
            return block + blocks_per_hash_table;
        }

        if (level == 1) {
            if (index < 28900) return step0;
            const uint32_t block = (index / 28900) * step1;
            return block + blocks_per_hash_table;
        }

        return step1;
    }

    uint64_t HashOffset(uint32_t index, int level) const {
        return RoundUp(header_size, kBlockSize) +
               (uint64_t(HashBlockNumber(index, level)) << 12);
    }

    uint32_t NextBlock(uint32_t index) const {
        const uint64_t offset =
            HashOffset(index, 0) + uint64_t(index % 170) * 0x18;
        const uint8_t* entry = At(offset, 0x18);
        return Be32(entry + 0x14) & 0xFFFFFF;
    }

    std::vector<uint8_t> data;
    uint32_t header_size = 0;
    uint32_t blocks_per_hash_table = 1;
};

}  // namespace uno_stfs
