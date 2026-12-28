#include "PlayerApp.h"
#include "core/Log.h"

int main() {
    // The application must outlive the browser-driven frame loop, so it has static storage.
    static vt::PlayerApp app;
    VT_LOG_INFO("Verteron player starting");
    return vt::RunApplication(app);
}
