#include "app/EditorApp.h"
#include "core/Log.h"

int main() {
    // The application must outlive the browser-driven frame loop, so it has static storage.
    static vt::editor::EditorApp app;
    VT_LOG_INFO("Verteron editor starting");
    return vt::RunApplication(app);
}
