#pragma once

// The Content Browser's file manager over EditorContext::Files(): a folder tree and the current folder's
// contents, a path bar with Up, and the usual operations (new folder, rename, cut / copy / paste, duplicate,
// delete; drag a file onto a folder to move it, with Ctrl to copy) from the right-click menus. "All files"
// lists every file in one table. Double click opens: text files in the code editor (the read-only preview
// in the demo), OBJ models into the scene (in a project), other files as a description in the Code Editor
// panel.

#include <optional>
#include <string>
#include <vector>

#include "core/EditorContext.h"

namespace vt::editor {

class FileManagerView {
public:
    // Re-lists the files when they changed (call once per frame before the counts).
    void Refresh(EditorContext& context);
    usize FolderCount() const { return m_folderCount; }
    usize FileCount() const { return m_fileCount; }

    void DrawFolders(EditorContext& context);
    void DrawAllFiles(EditorContext& context);

    // For tests and the self-test.
    const std::string& Folder() const { return m_folder; }
    void Navigate(std::string folder) { m_folder = std::move(folder); m_selected.clear(); }

private:
    struct Clipboard {
        std::string path;
        bool cut = false;
    };

    void DrawToolbar(EditorContext& context);
    void DrawTree(EditorContext& context, const std::string& folder, int depth);
    void DrawList(EditorContext& context);
    void DrawItemMenu(EditorContext& context, const FileNode& node);
    void DrawPopups(EditorContext& context);
    void DropTarget(EditorContext& context, const std::string& folder);
    void Open(EditorContext& context, const FileNode& node);
    void Paste(EditorContext& context, const std::string& folder);
    void StartRename(const std::string& path);
    // Runs an operation's result: reports the change, or the error in the status bar.
    void Finish(EditorContext& context, const FileChangeSet& changes, const std::string& error, const char* what);

    u64 m_revision = ~0ull;
    std::vector<FileNode> m_nodes; // every folder and file, sorted
    usize m_folderCount = 0;
    usize m_fileCount = 0;
    std::string m_folder;   // current folder ("" = project root)
    std::string m_selected; // selected item in the list
    std::optional<Clipboard> m_clipboard;
    std::string m_renamePath;
    bool m_openRename = false;
    char m_renameBuffer[128] = {};
    std::string m_deletePath;
    bool m_openDelete = false;
    char m_filter[64] = {};
};

} // namespace vt::editor
