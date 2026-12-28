#include "asset/GamePackage.h"

#include <cstring>
#include <filesystem>
#include <system_error>
#include <unordered_set>

#include "asset/FileReader.h"
#include "core/Format.h"

namespace vt {

namespace {

constexpr usize kHeaderBytes = 16;
constexpr u32 kMaxEntries = 1u << 20;
constexpr u32 kMaxPathBytes = 1024;

u32 ReadU32(const u8* p) {
    return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8) | (static_cast<u32>(p[2]) << 16) |
           (static_cast<u32>(p[3]) << 24);
}

u64 ReadU64(const u8* p) {
    return static_cast<u64>(ReadU32(p)) | (static_cast<u64>(ReadU32(p + 4)) << 32);
}

void AppendU32(std::vector<u8>& out, u32 value) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<u8>(value >> (8 * i)));
    }
}

void AppendU64(std::vector<u8>& out, u64 value) {
    AppendU32(out, static_cast<u32>(value));
    AppendU32(out, static_cast<u32>(value >> 32));
}

PackageIndex Fail(std::string error) {
    PackageIndex index;
    index.error = std::move(error);
    return index;
}

} // namespace

bool IsSafePackagePath(std::string_view path) {
    if (path.empty() || path.size() > kMaxPathBytes || path.front() == '/' || path.back() == '/') {
        return false;
    }
    usize start = 0;
    while (start <= path.size()) {
        usize end = path.find('/', start);
        if (end == std::string_view::npos) {
            end = path.size();
        }
        const std::string_view segment = path.substr(start, end - start);
        if (segment.empty() || segment == "." || segment == "..") {
            return false;
        }
        start = end + 1;
    }
    for (const char c : path) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7f || c == '\\' || c == ':') {
            return false;
        }
    }
    return true;
}

PackageIndex ReadPackageIndex(std::span<const u8> package) {
    if (package.size() < kHeaderBytes || std::memcmp(package.data(), kPackageMagic.data(), kPackageMagic.size()) != 0) {
        return Fail("not a Verteron game package");
    }
    const u32 count = ReadU32(package.data() + 8);
    if (count > kMaxEntries) {
        return Fail(Format("too many files ({})", count));
    }
    PackageIndex index;
    index.entries.reserve(count);
    std::unordered_set<std::string> seen;
    usize cursor = kHeaderBytes;
    for (u32 i = 0; i < count; ++i) {
        if (package.size() - cursor < 4) {
            return Fail("truncated file table");
        }
        const u32 pathBytes = ReadU32(package.data() + cursor);
        cursor += 4;
        if (pathBytes > kMaxPathBytes || package.size() - cursor < static_cast<usize>(pathBytes) + 16) {
            return Fail("truncated file table");
        }
        PackageEntry entry;
        entry.path.assign(reinterpret_cast<const char*>(package.data() + cursor), pathBytes);
        cursor += pathBytes;
        entry.offset = ReadU64(package.data() + cursor);
        entry.size = ReadU64(package.data() + cursor + 8);
        cursor += 16;
        if (!IsSafePackagePath(entry.path)) {
            return Fail(Format("invalid path '{}'", entry.path));
        }
        if (entry.offset > package.size() || entry.size > package.size() - entry.offset) {
            return Fail(Format("'{}' lies outside the package", entry.path));
        }
        if (!seen.insert(entry.path).second) {
            return Fail(Format("'{}' appears twice", entry.path));
        }
        index.entries.push_back(std::move(entry));
    }
    // File data must not overlap the table (a crafted package could otherwise alias it).
    for (const PackageEntry& entry : index.entries) {
        if (entry.size > 0 && entry.offset < cursor) {
            return Fail(Format("'{}' overlaps the file table", entry.path));
        }
    }
    index.ok = true;
    return index;
}

bool ExtractPackage(std::span<const u8> package, const std::string& root, std::string& error) {
    const PackageIndex index = ReadPackageIndex(package);
    if (!index.ok) {
        error = index.error;
        return false;
    }
    namespace fs = std::filesystem;
    NativeFileWriter writer;
    for (const PackageEntry& entry : index.entries) {
        const fs::path target = fs::path(root) / entry.path;
        std::error_code ec;
        fs::create_directories(target.parent_path(), ec);
        const std::string_view data(reinterpret_cast<const char*>(package.data() + entry.offset),
                                    static_cast<usize>(entry.size));
        if (!writer.WriteText(target.string(), data)) {
            error = Format("cannot write '{}'", entry.path);
            return false;
        }
    }
    return true;
}

std::vector<u8> BuildPackage(std::span<const PackageFile> files) {
    usize tableBytes = kHeaderBytes;
    for (const PackageFile& file : files) {
        tableBytes += 4 + file.path.size() + 16;
    }
    std::vector<u8> out;
    out.insert(out.end(), kPackageMagic.begin(), kPackageMagic.end());
    AppendU32(out, static_cast<u32>(files.size()));
    AppendU32(out, 0);
    u64 offset = tableBytes;
    for (const PackageFile& file : files) {
        AppendU32(out, static_cast<u32>(file.path.size()));
        out.insert(out.end(), file.path.begin(), file.path.end());
        AppendU64(out, offset);
        AppendU64(out, file.data.size());
        offset += file.data.size();
    }
    for (const PackageFile& file : files) {
        out.insert(out.end(), file.data.begin(), file.data.end());
    }
    return out;
}

} // namespace vt
