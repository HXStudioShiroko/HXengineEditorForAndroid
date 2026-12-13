#pragma once

#include "HXCore/AssetDatabase.h"
#include "HXCore/Project.h"
#include "HXCore/Toolchain.h"
#include "HXEditor/SkeletalImporter.h"

#include <string>

namespace hx {

struct ImportResult {
    bool Success = false;
    std::string Message;
    AssetEntry Entry;
};

class AssetImporter {
public:
    static ImportResult ImportImage(Project& project, AssetDatabase& assets, const std::string& source,
                                    const Toolchain& toolchain);
    static ImportResult ImportModel(Project& project, AssetDatabase& assets, const std::string& source,
                                    const Toolchain& toolchain, const ModelImportOptions& options = {});
    static ImportResult ImportVideo(Project& project, AssetDatabase& assets, const std::string& source,
                                    const Toolchain& toolchain, int fps = 12, int maxWidth = 960);
    static ImportResult Import2DAnimation(Project& project, AssetDatabase& assets, const std::string& source,
                                          const Toolchain& toolchain);
};

} // namespace hx
