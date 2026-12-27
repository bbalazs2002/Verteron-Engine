#include "TriangleApp.h"
#include "core/Log.h"

int main() {
    // The application must outlive the browser-driven frame loop, so it has static storage.
    static vt::TriangleApp app;
    VT_LOG_INFO("Verteron runtime starting");
    return vt::RunApplication(app);
}
