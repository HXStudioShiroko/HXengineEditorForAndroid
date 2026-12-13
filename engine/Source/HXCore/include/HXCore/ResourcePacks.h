#pragma once

#include <string>
#include <vector>

namespace hx::ResourcePacks {

// Extracts main*.obb resource packs next to the executable into Cache/ and
// returns the extracted project root. Windows uses a bundled 7z.exe; Android
// keeps assets inside the APK and returns false.
bool Mount(const std::string& executableDir, std::string& projectRoot);
std::vector<std::string> FindPacks(const std::string& executableDir);

} // namespace hx::ResourcePacks
