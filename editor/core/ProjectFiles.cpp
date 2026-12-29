#include "core/ProjectFiles.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

namespace vt::editor {

namespace fs = std::filesystem;

namespace {

bool Hidden(std::string_view name) {
    return !name.empty() && name.front() == '.';
}

// True if `path` is `base` or lies below it.
bool Within(std::string_view path, std::string_view base) {
    if (base.empty()) {
        return true;
    }
    return path == base || (path.size() > base.size() && path.substr(0, base.size()) == base && path[base.size()] == '/');
}

// "a/b" re-rooted from `from` to `to`: Rebase("x/a/b", "x", "y") = "y/a/b".
std::string Rebase(const std::string& path, const std::string& from, const std::string& to) {
    return to + path.substr(from.size());
}

void SortNodes(std::vector<FileNode>& nodes) {
    std::sort(nodes.begin(), nodes.end(), [](const FileNode& a, const FileNode& b) { return a.path < b.path; });
}

class DiskFileStore final : public IProjectFileStore {
public:
    explicit DiskFileStore(std::string root) : m_root(std::move(root)) {}

    std::vector<FileNode> List() const override {
        std::vector<FileNode> nodes;
        std::error_code error;
        const fs::path root(m_root);
        fs::recursive_directory_iterator it(root, error);
        for (const fs::recursive_directory_iterator end; !error && it != end; it.increment(error)) {
            const std::string name = it->path().filename().string();
            if (Hidden(name)) {
                if (it->is_directory(error)) {
                    it.disable_recursion_pending();
                }
                continue;
            }
            FileNode node;
            node.path = it->path().lexically_relative(root).generic_string();
            node.folder = it->is_directory(error);
            node.size = node.folder ? 0 : static_cast<u64>(it->file_size(error));
            nodes.push_back(std::move(node));
        }
        SortNodes(nodes);
        return nodes;
    }
    bool Exists(const std::string& path) const override {
        std::error_code error;
        return fs::exists(Full(path), error);
    }
    bool IsFolder(const std::string& path) const override {
        std::error_code error;
        return fs::is_directory(Full(path), error);
    }
    std::optional<std::string> Read(const std::string& path) const override {
        std::ifstream file(Full(path), std::ios::binary);
        if (!file) {
            return std::nullopt;
        }
        return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
    bool MakeFolder(const std::string& path, std::string& error) override {
        std::error_code code;
        if (!fs::create_directories(Full(path), code) && code) {
            error = code.message();
            return false;
        }
        return true;
    }
    bool Write(const std::string& path, std::string_view data, std::string& error) override {
        std::error_code code;
        fs::create_directories(Full(ParentFolder(path)), code);
        std::ofstream file(Full(path), std::ios::binary | std::ios::trunc);
        if (!file || !file.write(data.data(), static_cast<std::streamsize>(data.size()))) {
            error = "could not write " + path;
            return false;
        }
        return true;
    }
    bool Move(const std::string& from, const std::string& to, std::string& error) override {
        std::error_code code;
        fs::create_directories(Full(ParentFolder(to)), code);
        fs::rename(Full(from), Full(to), code);
        if (code) {
            error = code.message();
            return false;
        }
        return true;
    }
    bool Copy(const std::string& from, const std::string& to, std::string& error) override {
        std::error_code code;
        fs::create_directories(Full(ParentFolder(to)), code);
        fs::copy(Full(from), Full(to), fs::copy_options::recursive, code);
        if (code) {
            error = code.message();
            return false;
        }
        return true;
    }
    bool Remove(const std::string& path, std::string& error) override {
        std::error_code code;
        fs::remove_all(Full(path), code);
        if (code) {
            error = code.message();
            return false;
        }
        return true;
    }

private:
    fs::path Full(const std::string& path) const { return path.empty() ? fs::path(m_root) : fs::path(m_root) / path; }

    std::string m_root;
};

} // namespace

std::unique_ptr<IProjectFileStore> MakeDiskFileStore(std::string root) {
    return std::make_unique<DiskFileStore>(std::move(root));
}

// ---- Paths ----------------------------------------------------------------------------------------------

std::string ParentFolder(std::string_view path) {
    const usize slash = path.find_last_of('/');
    return slash == std::string_view::npos ? std::string() : std::string(path.substr(0, slash));
}

std::string_view FileNameOf(std::string_view path) {
    const usize slash = path.find_last_of('/');
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

std::string JoinPath(std::string_view folder, std::string_view name) {
    return folder.empty() ? std::string(name) : std::string(folder) + "/" + std::string(name);
}

bool ValidFileName(std::string_view name, std::string& error) {
    if (name.empty()) {
        error = "the name is empty";
    } else if (name.find_first_of("/\\") != std::string_view::npos) {
        error = "a name cannot contain / or \\";
    } else if (name.front() == '.') {
        error = "a name cannot start with a dot";
    } else if (name.find_first_of(":*?\"<>|") != std::string_view::npos) {
        error = "a name cannot contain : * ? \" < > |";
    } else {
        return true;
    }
    return false;
}

// ---- MemoryFileStore -------------------------------------------------------------------------------------

void MemoryFileStore::Seed(const std::string& path, std::string data, u64 size) {
    m_files.push_back({path, std::move(data), size});
}

std::vector<FileNode> MemoryFileStore::List() const {
    std::vector<FileNode> nodes;
    std::vector<std::string> folders = m_folders;
    for (const File& file : m_files) {
        for (std::string parent = ParentFolder(file.path); !parent.empty(); parent = ParentFolder(parent)) {
            folders.push_back(parent);
        }
        if (!Hidden(FileNameOf(file.path))) {
            nodes.push_back({file.path, false, file.size});
        }
    }
    std::sort(folders.begin(), folders.end());
    folders.erase(std::unique(folders.begin(), folders.end()), folders.end());
    for (std::string& folder : folders) {
        nodes.push_back({std::move(folder), true, 0});
    }
    SortNodes(nodes);
    return nodes;
}

bool MemoryFileStore::Exists(const std::string& path) const {
    if (path.empty()) {
        return true;
    }
    return std::any_of(m_files.begin(), m_files.end(), [&](const File& f) { return Within(f.path, path); }) ||
           std::any_of(m_folders.begin(), m_folders.end(), [&](const std::string& f) { return Within(f, path); });
}

bool MemoryFileStore::IsFolder(const std::string& path) const {
    if (path.empty()) {
        return true;
    }
    return std::any_of(m_files.begin(), m_files.end(), [&](const File& f) { return f.path != path && Within(f.path, path); }) ||
           std::any_of(m_folders.begin(), m_folders.end(), [&](const std::string& f) { return Within(f, path); });
}

std::optional<std::string> MemoryFileStore::Read(const std::string& path) const {
    const auto it = std::find_if(m_files.begin(), m_files.end(), [&](const File& f) { return f.path == path; });
    if (it == m_files.end()) {
        return std::nullopt;
    }
    return it->data;
}

bool MemoryFileStore::MakeFolder(const std::string& path, std::string&) {
    m_folders.push_back(path);
    return true;
}

bool MemoryFileStore::Write(const std::string& path, std::string_view data, std::string&) {
    const auto it = std::find_if(m_files.begin(), m_files.end(), [&](const File& f) { return f.path == path; });
    if (it != m_files.end()) {
        it->data = std::string(data);
        it->size = data.size();
    } else {
        m_files.push_back({path, std::string(data), data.size()});
    }
    return true;
}

bool MemoryFileStore::Move(const std::string& from, const std::string& to, std::string&) {
    for (File& file : m_files) {
        if (Within(file.path, from)) {
            file.path = Rebase(file.path, from, to);
        }
    }
    for (std::string& folder : m_folders) {
        if (Within(folder, from)) {
            folder = Rebase(folder, from, to);
        }
    }
    return true;
}

bool MemoryFileStore::Copy(const std::string& from, const std::string& to, std::string&) {
    const usize files = m_files.size();
    for (usize i = 0; i < files; ++i) {
        if (Within(m_files[i].path, from)) {
            File copy = m_files[i];
            copy.path = Rebase(copy.path, from, to);
            m_files.push_back(std::move(copy));
        }
    }
    const usize folders = m_folders.size();
    for (usize i = 0; i < folders; ++i) {
        if (Within(m_folders[i], from)) {
            m_folders.push_back(Rebase(m_folders[i], from, to));
        }
    }
    return true;
}

bool MemoryFileStore::Remove(const std::string& path, std::string&) {
    std::erase_if(m_files, [&](const File& f) { return Within(f.path, path); });
    std::erase_if(m_folders, [&](const std::string& f) { return Within(f, path); });
    return true;
}

// ---- ProjectFiles ----------------------------------------------------------------------------------------

ProjectFiles::ProjectFiles(std::unique_ptr<IProjectFileStore> store) : m_store(std::move(store)) {}

std::vector<FileNode> ProjectFiles::Children(const std::string& folder) const {
    std::vector<FileNode> children;
    for (FileNode& node : m_store->List()) {
        if (ParentFolder(node.path) == folder) {
            children.push_back(std::move(node));
        }
    }
    std::stable_sort(children.begin(), children.end(), [](const FileNode& a, const FileNode& b) {
        if (a.folder != b.folder) {
            return a.folder;
        }
        return a.path < b.path;
    });
    return children;
}

std::vector<std::string> ProjectFiles::FilesAt(const std::string& path) const {
    std::vector<std::string> files;
    if (!m_store->IsFolder(path)) {
        files.push_back(path);
        return files;
    }
    for (const FileNode& node : m_store->List()) {
        if (!node.folder && Within(node.path, path)) {
            files.push_back(node.path);
        }
    }
    // The hidden keep file of empty folders is not listed but saved: report it too.
    for (const FileNode& node : m_store->List()) {
        if (node.folder && Within(node.path, path)) {
            const std::string keep = JoinPath(node.path, kFolderKeepFile);
            if (m_store->Exists(keep)) {
                files.push_back(keep);
            }
        }
    }
    if (const std::string keep = JoinPath(path, kFolderKeepFile); m_store->Exists(keep)) {
        files.push_back(keep);
    }
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());
    return files;
}

std::string ProjectFiles::FreeName(const std::string& folder, std::string_view name, bool copySuffix) const {
    if (!m_store->Exists(JoinPath(folder, name))) {
        return std::string(name);
    }
    std::string_view stem = name;
    std::string_view extension;
    if (const usize dot = name.find_last_of('.'); dot != std::string_view::npos && dot > 0) {
        stem = name.substr(0, dot);
        extension = name.substr(dot);
    }
    for (int i = 1;; ++i) {
        std::string candidate(stem);
        if (copySuffix) {
            candidate += i == 1 ? " copy" : " copy " + std::to_string(i);
        } else {
            candidate += " " + std::to_string(i + 1);
        }
        candidate += extension;
        if (!m_store->Exists(JoinPath(folder, candidate))) {
            return candidate;
        }
    }
}

std::optional<std::string> ProjectFiles::NewFolder(const std::string& parent, FileChangeSet& changes, std::string& error) {
    if (!m_store->IsFolder(parent)) {
        error = "no folder " + parent;
        return std::nullopt;
    }
    const std::string path = JoinPath(parent, FreeName(parent, "New folder", false));
    const std::string keep = JoinPath(path, kFolderKeepFile);
    if (!m_store->MakeFolder(path, error) || !m_store->Write(keep, {}, error)) {
        return std::nullopt;
    }
    changes.written.push_back(keep);
    return path;
}

std::optional<std::string> ProjectFiles::Rename(const std::string& path, std::string_view newName, FileChangeSet& changes,
                                                std::string& error) {
    if (path.empty() || !m_store->Exists(path)) {
        error = "nothing to rename";
        return std::nullopt;
    }
    if (!ValidFileName(newName, error)) {
        return std::nullopt;
    }
    if (FileNameOf(path) == newName) {
        return path;
    }
    const std::string target = JoinPath(ParentFolder(path), newName);
    if (m_store->Exists(target)) {
        error = std::string(newName) + " already exists";
        return std::nullopt;
    }
    const std::vector<std::string> before = FilesAt(path);
    if (!m_store->Move(path, target, error)) {
        return std::nullopt;
    }
    for (const std::string& file : before) {
        changes.removed.push_back(file);
        changes.written.push_back(Rebase(file, path, target));
    }
    changes.removed.push_back(path);
    return target;
}

std::optional<std::string> ProjectFiles::MoveInto(const std::string& path, const std::string& folder, FileChangeSet& changes,
                                                  std::string& error) {
    if (path.empty() || !m_store->Exists(path)) {
        error = "nothing to move";
        return std::nullopt;
    }
    if (!m_store->IsFolder(folder)) {
        error = "no folder " + folder;
        return std::nullopt;
    }
    if (ParentFolder(path) == folder) {
        return path;
    }
    if (Within(folder, path)) {
        error = "a folder cannot be moved into itself";
        return std::nullopt;
    }
    const std::string target = JoinPath(folder, FileNameOf(path));
    if (m_store->Exists(target)) {
        error = std::string(FileNameOf(path)) + " already exists in " + (folder.empty() ? "the project" : folder);
        return std::nullopt;
    }
    const std::vector<std::string> before = FilesAt(path);
    if (!m_store->Move(path, target, error)) {
        return std::nullopt;
    }
    for (const std::string& file : before) {
        changes.removed.push_back(file);
        changes.written.push_back(Rebase(file, path, target));
    }
    changes.removed.push_back(path);
    return target;
}

std::optional<std::string> ProjectFiles::CopyInto(const std::string& path, const std::string& folder, FileChangeSet& changes,
                                                  std::string& error) {
    if (path.empty() || !m_store->Exists(path)) {
        error = "nothing to copy";
        return std::nullopt;
    }
    if (!m_store->IsFolder(folder)) {
        error = "no folder " + folder;
        return std::nullopt;
    }
    if (m_store->IsFolder(path) && Within(folder, path)) {
        error = "a folder cannot be copied into itself";
        return std::nullopt;
    }
    const std::string target = JoinPath(folder, FreeName(folder, FileNameOf(path), true));
    const std::vector<std::string> before = FilesAt(path);
    if (!m_store->Copy(path, target, error)) {
        return std::nullopt;
    }
    for (const std::string& file : before) {
        changes.written.push_back(Rebase(file, path, target));
    }
    return target;
}

bool ProjectFiles::Delete(const std::string& path, FileChangeSet& changes, std::string& error) {
    if (path.empty() || !m_store->Exists(path)) {
        error = "nothing to delete";
        return false;
    }
    const std::vector<std::string> before = FilesAt(path);
    if (!m_store->Remove(path, error)) {
        return false;
    }
    changes.removed.insert(changes.removed.end(), before.begin(), before.end());
    if (std::find(before.begin(), before.end(), path) == before.end()) {
        changes.removed.push_back(path);
    }
    return true;
}

} // namespace vt::editor
