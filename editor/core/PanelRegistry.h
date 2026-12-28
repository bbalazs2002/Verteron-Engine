#pragma once

// Owns the editor panels and their open/closed state. Panels are registered explicitly at start-up
// (RegisterBuiltinPanels): self-registration through static initializers is unreliable in static
// libraries (the linker drops unreferenced objects).

#include <memory>
#include <vector>

#include "core/IEditorPanel.h"

namespace vt::editor {

class PanelRegistry {
public:
    struct Entry {
        std::unique_ptr<IEditorPanel> panel;
        PanelInfo info;
        bool open = true;
    };

    template <typename T, typename... Args>
    T& Register(Args&&... args) {
        auto panel = std::make_unique<T>(std::forward<Args>(args)...);
        T& reference = *panel;
        const PanelInfo info = panel->Info();
        m_entries.push_back(Entry{std::move(panel), info, info.openByDefault});
        return reference;
    }

    std::vector<Entry>& Entries() { return m_entries; }
    const std::vector<Entry>& Entries() const { return m_entries; }
    Entry* Find(std::string_view id);
    void Clear() { m_entries.clear(); }

private:
    std::vector<Entry> m_entries;
};

} // namespace vt::editor
