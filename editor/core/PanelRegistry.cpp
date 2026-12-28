#include "core/PanelRegistry.h"

namespace vt::editor {

PanelRegistry::Entry* PanelRegistry::Find(std::string_view id) {
    for (Entry& entry : m_entries) {
        if (entry.info.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace vt::editor
