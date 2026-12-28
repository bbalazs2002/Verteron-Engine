#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

#include "asset/FileReader.h"
#include "asset/GamePackage.h"
#include "project/GameManifest.h"

namespace vt {
namespace {

std::vector<u8> Sample() {
    const std::string wasm("\0asm\1\0\0\0", 8); // binary data with zero bytes survives
    const std::vector<PackageFile> files = {
        {"project.json", R"({"format":"verteron.game","version":1,"name":"Demo","scene":"scenes/main.vtscene"})"},
        {"scenes/main.vtscene", "{}"},
        {"build/game.wasm", wasm},
        {"assets/empty.txt", ""},
    };
    return BuildPackage(files);
}

TEST(GamePackage, ReadsWhatItWrote) {
    const std::vector<u8> package = Sample();
    const PackageIndex index = ReadPackageIndex(package);
    ASSERT_TRUE(index.ok) << index.error;
    ASSERT_EQ(index.entries.size(), 4u);
    EXPECT_EQ(index.entries[2].path, "build/game.wasm");
    EXPECT_EQ(index.entries[2].size, 8u);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(package.data() + index.entries[2].offset), 4),
              std::string("\0asm", 4));
    EXPECT_EQ(index.entries[3].size, 0u);
}

// The same bytes as the TypeScript writer's test (server/test/export.test.ts): one file "a.txt" = "hi".
TEST(GamePackage, MatchesTheExportFormat) {
    const std::vector<PackageFile> files = {{"a.txt", "hi"}};
    const std::vector<u8> package = BuildPackage(files);
    const u8 golden[] = {'V', 'T', 'P', 'A', 'K', '0', '0', '1', 1, 0, 0, 0, 0, 0, 0, 0,
                         5, 0, 0, 0, 'a', '.', 't', 'x', 't', 41, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0,
                         'h', 'i'};
    ASSERT_EQ(package, std::vector<u8>(std::begin(golden), std::end(golden)));
}

TEST(GamePackage, RejectsUnsafePaths) {
    for (const char* path : {"", "/etc/passwd", "../x", "a/../b", "a//b", "a/./b", "a/", "C:/x", "a\\b", "a\x01"}) {
        EXPECT_FALSE(IsSafePackagePath(path)) << path;
        const std::vector<PackageFile> files = {{path, "x"}};
        EXPECT_FALSE(ReadPackageIndex(BuildPackage(files)).ok) << path;
    }
    for (const char* path : {"project.json", "assets/rock/Rock.obj", "a.b/c..d/.hidden"}) {
        EXPECT_TRUE(IsSafePackagePath(path)) << path;
    }
}

TEST(GamePackage, RejectsDamagedPackages) {
    std::vector<u8> package = Sample();
    EXPECT_FALSE(ReadPackageIndex(std::span<const u8>(package.data(), 10)).ok);       // truncated header
    EXPECT_FALSE(ReadPackageIndex(std::span<const u8>(package.data(), 40)).ok);       // truncated table
    EXPECT_FALSE(ReadPackageIndex(std::span<const u8>(package.data(), package.size() - 1)).ok); // data cut off
    std::vector<u8> wrongMagic = package;
    wrongMagic[5] = 'X';
    EXPECT_FALSE(ReadPackageIndex(wrongMagic).ok);
    const std::vector<PackageFile> twice = {{"a", "1"}, {"a", "2"}};
    EXPECT_FALSE(ReadPackageIndex(BuildPackage(twice)).ok);
    // An entry pointing into the file table.
    std::vector<u8> overlapping = BuildPackage(std::vector<PackageFile>{{"a", "xyz"}});
    overlapping[16 + 4 + 1] = 0; // offset low byte -> 0
    EXPECT_FALSE(ReadPackageIndex(overlapping).ok);
}

TEST(GamePackage, ExtractsIntoADirectory) {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "vt_package_test";
    fs::remove_all(root);
    std::string error;
    ASSERT_TRUE(ExtractPackage(Sample(), root.string(), error)) << error;
    NativeFileReader reader;
    EXPECT_EQ(reader.ReadText((root / "scenes/main.vtscene").string()), std::optional<std::string>("{}"));
    EXPECT_EQ(reader.ReadText((root / "build/game.wasm").string())->size(), 8u);
    EXPECT_TRUE(fs::exists(root / "assets/empty.txt"));
    fs::remove_all(root);
}

TEST(GameManifest, ParsesAndValidates) {
    GameManifestResult ok = ParseGameManifest(
        R"({"format":"verteron.game","version":1,"name":"Orbit","scene":"scenes/main.vtscene","module":"build/game.wasm","engine":"0.0.3"})");
    ASSERT_TRUE(ok.ok) << ok.error;
    EXPECT_EQ(ok.manifest.name, "Orbit");
    EXPECT_EQ(ok.manifest.module, "build/game.wasm");
    EXPECT_EQ(ok.manifest.engine, "0.0.3");
    EXPECT_TRUE(ParseGameManifest(R"({"format":"verteron.game","version":1,"scene":"s.vtscene"})").ok); // no code
    EXPECT_FALSE(ParseGameManifest("not json").ok);
    EXPECT_FALSE(ParseGameManifest(R"({"format":"verteron.scene","version":1,"scene":"s"})").ok);
    EXPECT_FALSE(ParseGameManifest(R"({"format":"verteron.game","version":2,"scene":"s"})").ok);
    EXPECT_FALSE(ParseGameManifest(R"({"format":"verteron.game","version":1})").ok);
    EXPECT_FALSE(ParseGameManifest(R"({"format":"verteron.game","version":1,"scene":"../s"})").ok);
    EXPECT_FALSE(ParseGameManifest(R"({"format":"verteron.game","version":1,"scene":"s","module":"/x.wasm"})").ok);
}

} // namespace
} // namespace vt
