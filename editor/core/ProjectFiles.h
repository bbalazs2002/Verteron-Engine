#pragma once

// The project's files for the Content Browser's file manager: folders and files, and the operations a file
// manager needs (new folder, rename, move, copy, delete). The storage is behind IProjectFileStore: the
// working copy on disk (/project) inside a server project, or an in-memory sample project in the demo, where
// the same operations work but nothing is saved.
//
// Every operation reports what it changed as a FileChangeSet (file paths written and paths removed), which
// the editor passes on: assets and game code reload, the local folder mirrors it, the project becomes dirty.
//
// Paths are relative to the project root, "/" separated, without leading or trailing slashes; "" is the
// root. An empty folder holds a `.vtkeep` file so that it is saved; `.`-files are not listed.

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/Base.h"

namespace vt::editor {

struct FileNode {
    std::string path;
    bool folder = false;
    u64 size = 0; // bytes (files)
};

class IProjectFileStore {
public:
    virtual ~IProjectFileStore() = default;
    // Every folder and file (`.`-files not included), sorted by path.
    virtual std::vector<FileNode> List() const = 0;
    virtual bool Exists(const std::string& path) const = 0;
    virtual bool IsFolder(const std::string& path) const = 0;
    // The text of a file, if it is stored as text (the demo) or readable (disk).
    virtual std::optional<std::string> Read(const std::string& path) const = 0;
    virtual bool MakeFolder(const std::string& path, std::string& error) = 0;
    virtual bool Write(const std::string& path, std::string_view data, std::string& error) = 0;
    // Renames or moves a file or folder; `to` must not exist.
    virtual bool Move(const std::string& from, const std::string& to, std::string& error) = 0;
    // Copies a file or a folder with its contents; `to` must not exist.
    virtual bool Copy(const std::string& from, const std::string& to, std::string& error) = 0;
    // Removes a file or a folder with its contents.
    virtual bool Remove(const std::string& path, std::string& error) = 0;
};

// The working copy on disk.
std::unique_ptr<IProjectFileStore> MakeDiskFileStore(std::string root);

// An in-memory store; `Seed` fills it (the demo's sample project).
class MemoryFileStore final : public IProjectFileStore {
public:
    void Seed(const std::string& path, std::string data, u64 size);

    std::vector<FileNode> List() const override;
    bool Exists(const std::string& path) const override;
    bool IsFolder(const std::string& path) const override;
    std::optional<std::string> Read(const std::string& path) const override;
    bool MakeFolder(const std::string& path, std::string& error) override;
    bool Write(const std::string& path, std::string_view data, std::string& error) override;
    bool Move(const std::string& from, const std::string& to, std::string& error) override;
    bool Copy(const std::string& from, const std::string& to, std::string& error) override;
    bool Remove(const std::string& path, std::string& error) override;

private:
    struct File {
        std::string path;
        std::string data;
        u64 size = 0;
    };
    std::vector<File> m_files;
    std::vector<std::string> m_folders; // explicit folders (the others follow from the files)
};

struct FileChangeSet {
    std::vector<std::string> written; // files created or changed
    std::vector<std::string> removed; // files and folders gone (the folder itself and the files below it)
    bool Empty() const { return written.empty() && removed.empty(); }
};

inline constexpr std::string_view kFolderKeepFile = ".vtkeep";

// "a/b/c.txt" → "a/b"; "c.txt" → "" (the folder that holds a path).
std::string ParentFolder(std::string_view path);
// "a/b/c.txt" → "c.txt".
std::string_view FileNameOf(std::string_view path);
// "a" + "b.txt" → "a/b.txt"; "" + "b.txt" → "b.txt".
std::string JoinPath(std::string_view folder, std::string_view name);

class ProjectFiles {
public:
    explicit ProjectFiles(std::unique_ptr<IProjectFileStore> store);
    VT_NON_COPYABLE(ProjectFiles);

    IProjectFileStore& Store() { return *m_store; }
    const IProjectFileStore& Store() const { return *m_store; }

    // The folders and files directly inside `folder` (folders first, then by name).
    std::vector<FileNode> Children(const std::string& folder) const;

    // Each returns the new path (or the removed one), or nothing with `error` set.
    std::optional<std::string> NewFolder(const std::string& parent, FileChangeSet& changes, std::string& error);
    std::optional<std::string> Rename(const std::string& path, std::string_view newName, FileChangeSet& changes,
                                      std::string& error);
    std::optional<std::string> MoveInto(const std::string& path, const std::string& folder, FileChangeSet& changes,
                                        std::string& error);
    // Copies into `folder`; in the same folder (or on a name clash) the copy is named "name copy.ext".
    std::optional<std::string> CopyInto(const std::string& path, const std::string& folder, FileChangeSet& changes,
                                        std::string& error);
    bool Delete(const std::string& path, FileChangeSet& changes, std::string& error);

    // A name in `folder` that does not exist yet: `name`, else "stem copy.ext", "stem copy 2.ext"...
    // (`copySuffix`) or "name 2" (folders).
    std::string FreeName(const std::string& folder, std::string_view name, bool copySuffix) const;

private:
    // The files at or below `path` (a file: itself).
    std::vector<std::string> FilesAt(const std::string& path) const;

    std::unique_ptr<IProjectFileStore> m_store;
};

// Checks a file or folder name typed by the user (no slashes, not "." or "..", not empty, no leading ".").
bool ValidFileName(std::string_view name, std::string& error);

} // namespace vt::editor
