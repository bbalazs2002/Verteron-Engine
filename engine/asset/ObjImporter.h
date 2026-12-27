#pragma once

// OBJ + MTL importer (OBJ is the default model format).

#include <string>
#include <string_view>
#include <vector>

#include "asset/FileReader.h"
#include "asset/MaterialDesc.h"
#include "geometry/MeshData.h"

namespace vt {

struct ImportedModel {
    std::vector<MeshData> meshes; // one per OBJ object/group
    std::vector<MaterialDesc> materials;
    std::vector<std::string> warnings;
};

struct ObjImportResult {
    bool success = false;
    std::string error;
    ImportedModel model;
};

class ObjImporter {
public:
    // `baseDirectory` is prepended to MTL file names when they are read through `files`.
    // `files` may be null: materials are then skipped with a warning.
    static ObjImportResult Import(std::string_view objText, std::string_view baseDirectory, IFileReader* files);
};

} // namespace vt
