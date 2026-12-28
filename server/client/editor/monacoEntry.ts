// The code editor bundle, loaded on first use (Architecture 12.3): Monaco's core with C++ and WGSL syntax
// highlighting only (no language services, workers beyond the core one, or minimap).

import * as monaco from "monaco-editor/editor/editor.api";
import "monaco-editor/languages/definitions/cpp/register";
import "monaco-editor/languages/definitions/wgsl/register";

export { monaco };
