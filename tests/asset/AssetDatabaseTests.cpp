#include <gtest/gtest.h>

#include <set>
#include <string>
#include <vector>

#include "asset/AssetDatabase.h"
#include "core/Guid.h"

namespace vt {
namespace {

TEST(Guid, GeneratesUniqueVersion4IdsAndRoundTripsText) {
    std::set<std::string> seen;
    for (int i = 0; i < 1000; ++i) {
        const Guid guid = Guid::Generate();
        const std::string text = guid.ToString();
        ASSERT_EQ(text.size(), 36u);
        EXPECT_EQ(text[14], '4');
        EXPECT_TRUE(seen.insert(text).second);
        Guid parsed;
        ASSERT_TRUE(Guid::Parse(text, parsed));
        EXPECT_EQ(parsed, guid);
    }
    Guid parsed;
    EXPECT_TRUE(Guid::Parse("0123ABCD-4567-89ab-cdef-0123456789AB", parsed));
    EXPECT_EQ(parsed.ToString(), "0123abcd-4567-89ab-cdef-0123456789ab");
    EXPECT_FALSE(Guid::Parse("0123abcd-4567-89ab-cdef-0123456789a", parsed));
    EXPECT_FALSE(Guid::Parse("0123abcd_4567-89ab-cdef-0123456789ab", parsed));
    EXPECT_FALSE(Guid::Parse("0123abcg-4567-89ab-cdef-0123456789ab", parsed));
}

TEST(AssetDatabase, CreatesMetaFilesAndKeepsGuidsAcrossSessions) {
    MemoryFileSystem files;
    files.WriteText("models/rock.obj", "v 0 0 0");
    Guid guid;
    {
        AssetDatabase database(files, files);
        std::string error;
        const auto imported = database.Import("models/rock.obj", "obj", error);
        ASSERT_TRUE(imported) << error;
        guid = *imported;
        EXPECT_TRUE(files.Exists("models/rock.obj.meta"));
        EXPECT_EQ(database.Find(guid)->meta.importer, "obj");
    }
    // A new session reads the existing .meta file: same GUID.
    AssetDatabase database(files, files);
    std::string error;
    EXPECT_EQ(database.Import("models/rock.obj", "obj", error), guid);
}

TEST(AssetDatabase, MoveKeepsTheGuidAndCopiesGetNewOnes) {
    MemoryFileSystem files;
    AssetDatabase database(files, files);
    std::string error;
    const Guid guid = *database.Import("a.obj", "obj", error);

    ASSERT_TRUE(database.Move("a.obj", "props/b.obj"));
    EXPECT_EQ(database.Find(guid)->path, "props/b.obj");
    EXPECT_EQ(database.FindByPath("a.obj"), nullptr);

    // A copied file brings a copy of the .meta (same GUID): it must get its own.
    files.WriteText("copy.obj.meta", *files.ReadText("a.obj.meta"));
    const auto copy = database.Import("copy.obj", "obj", error);
    ASSERT_TRUE(copy) << error;
    EXPECT_NE(*copy, guid);
    EXPECT_EQ(database.Count(), 2u);
}

TEST(AssetDatabase, SettingsRemoveAndCorruptMeta) {
    MemoryFileSystem files;
    AssetDatabase database(files, files);
    std::string error;
    const Guid guid = *database.Import("tex.png", "texture", error);
    JsonValue settings = JsonValue::MakeObject();
    settings.Set("srgb", true);
    ASSERT_TRUE(database.UpdateSettings(guid, settings));
    EXPECT_NE(files.ReadText("tex.png.meta")->find("\"srgb\": true"), std::string::npos);

    ASSERT_TRUE(database.Remove("tex.png"));
    EXPECT_FALSE(files.Exists("tex.png.meta"));
    EXPECT_EQ(database.Find(guid), nullptr);

    files.WriteText("bad.obj.meta", "{ not json");
    EXPECT_FALSE(database.Import("bad.obj", "obj", error));
    EXPECT_NE(error.find("bad.obj.meta"), std::string::npos);
}

TEST(AssetDatabase, NotifiesListenersAboutChanges) {
    MemoryFileSystem files;
    AssetDatabase database(files, files);
    std::string error;
    const Guid guid = *database.Import("shader.wgsl", "wgsl", error);
    std::vector<Guid> changed;
    const auto id = database.AddChangeListener([&](const AssetRecord& record) { changed.push_back(record.meta.guid); });
    database.NotifyChanged("shader.wgsl");
    database.NotifyChanged("unknown.wgsl");
    database.RemoveChangeListener(id);
    database.NotifyChanged("shader.wgsl");
    ASSERT_EQ(changed.size(), 1u);
    EXPECT_EQ(changed[0], guid);
}

} // namespace
} // namespace vt
