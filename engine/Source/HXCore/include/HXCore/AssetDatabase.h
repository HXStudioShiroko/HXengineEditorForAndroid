#pragma once

#include "HXCore/Project.h"

#include <string>
#include <vector>

namespace hx {

enum class AssetType { Image, Model, Video, Audio, Animation2D, Other };

const char* AssetTypeName(AssetType type);
AssetType ParseAssetType(const std::string& text);

struct AssetEntry {
    AssetType Type = AssetType::Other;
    std::string Name;
    // Path is relative to the project root, e.g. Assets/Images/foo.bmp.
    std::string Path;
    // Free-form per-type metadata: fps=15;frames=120;fit=fill;source=...
    std::string Meta;

    std::string MetaValue(const std::string& key) const;
};

// Assets/assets.hxassets is a small UTF-8 tab-separated manifest. It stays in
// the project so the editor and runtime can resolve imported assets without a
// database service.
class AssetDatabase {
public:
    bool Load(const Project& project);
    bool Save() const;

    const std::vector<AssetEntry>& Entries() const { return m_entries; }
    std::vector<AssetEntry>& Entries() { return m_entries; }
    const Project& GetProject() const { return m_project; }

    AssetEntry* Find(const std::string& path);
    const AssetEntry* Find(const std::string& path) const;
    AssetEntry* FindByName(const std::string& name);

    AssetEntry& Add(AssetType type, const std::string& name, const std::string& path, const std::string& meta = {});
    void Remove(const std::string& path);
    void Clear() { m_entries.clear(); }

private:
    Project m_project;
    std::vector<AssetEntry> m_entries;
};

} // namespace hx
