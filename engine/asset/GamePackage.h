#pragma once

// Exported game package (game.pak, Architecture 18): the runtime files of a project in one file, so the
// player downloads them with one request. The editor's export (server/src/export/package.ts) writes it;
// the player reads it and unpacks it into its in-memory file system. Little-endian:
//
//   "VTPAK001"                    magic and format version (8 bytes)
//   u32 count, u32 reserved (0)
//   count x { u32 pathBytes, path (UTF-8, '/'-separated, relative), u64 offset, u64 size }
//   file data (offsets count from the start of the package)

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/Base.h"

namespace vt {

inline constexpr std::string_view kPackageMagic = "VTPAK001";
inline constexpr std::string_view kPackageManifest = "project.json"; // verteron.game manifest

struct PackageEntry {
    std::string path;
    u64 offset = 0;
    u64 size = 0;
};

struct PackageIndex {
    bool ok = false;
    std::string error;
    std::vector<PackageEntry> entries;
};

// A relative path without empty, "." or ".." segments, backslashes, drive letters or control characters.
bool IsSafePackagePath(std::string_view path);

// Validates the header and every entry (bounds, paths, duplicates).
PackageIndex ReadPackageIndex(std::span<const u8> package);

// Unpacks every file of `package` under the directory `root` (created as needed). False with `error` if the
// package is invalid or a file cannot be written.
bool ExtractPackage(std::span<const u8> package, const std::string& root, std::string& error);

struct PackageFile {
    std::string path;
    std::string_view data;
};
// Builds a package (tests and native tools; the export writes the same format in TypeScript).
std::vector<u8> BuildPackage(std::span<const PackageFile> files);

} // namespace vt
