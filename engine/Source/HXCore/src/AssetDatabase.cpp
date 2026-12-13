#include "HXCore/AssetDatabase.h"

#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"

#include <algorithm>
#include <sstream>

namespace hx {

const char* AssetTypeName(AssetType type) {
    switch (type) {
        case AssetType::Image: return "image";
        case AssetType::Model: return "model";
        case AssetType::Video: return "video";
        case AssetType::Audio: return "audio";
        case AssetType::Animation2D: return "animation2d";
        default: return "other";
    }
}

AssetType ParseAssetType(const std::string& text) {
    if (text == "image") return AssetType::Image;
    if (text == "model") return AssetType::Model;
    if (text == "video") return AssetType::Video;
    if (text == "audio") return AssetType::Audio;
    if (text == "animation2d") return AssetType::Animation2D;
    return AssetType::Other;
}

std::string AssetEntry::MetaValue(const std::string& key) const {
    size_t start = 0;
    while (start < Meta.size()) {
        const size_t end = Meta.find(';', start);
        const std::string pair = Meta.substr(start, end == std::string::npos ? std::string::npos : end - start);
        const size_t equals = pair.find('=');
        if (equals != std::string::npos && pair.substr(0, equals) == key) return pair.substr(equals + 1);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return {};
}

bool AssetDatabase::Load(const Project& project) {
    m_project = project;
    m_entries.clear();
    const std::string path = project.AssetsFile();
    const std::string text = FileSystem::ReadText(path);
    if (text.empty()) return false;

    std::istringstream stream(text);
    std::string line;
    bool first = true;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (first) {
            first = false;
            if (line.rfind("HXASSETS", 0) == 0) continue;
        }
        if (line.empty() || line[0] == '#') continue;

        std::vector<std::string> columns;
        size_t start = 0;
        while (start <= line.size()) {
            const size_t tab = line.find('\t', start);
            columns.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
            if (tab == std::string::npos) break;
            start = tab + 1;
        }
        if (columns.size() < 3) continue;

        AssetEntry entry;
        entry.Type = ParseAssetType(columns[0]);
        entry.Name = columns[1];
        entry.Path = columns[2];
        if (columns.size() > 3) entry.Meta = columns[3];
        m_entries.push_back(std::move(entry));
    }
    HX_LOG_INFO("资源清单已加载：%u 项（%s）", static_cast<unsigned>(m_entries.size()), path.c_str());
    return true;
}

bool AssetDatabase::Save() const {
    if (!m_project.IsLoaded()) return false;
    std::ostringstream stream;
    stream << "HXASSETS\t1\n";
    for (const AssetEntry& entry : m_entries) {
        stream << AssetTypeName(entry.Type) << '\t' << entry.Name << '\t' << entry.Path << '\t' << entry.Meta << '\n';
    }
    return FileSystem::WriteText(m_project.AssetsFile(), stream.str());
}

AssetEntry* AssetDatabase::Find(const std::string& path) {
    for (AssetEntry& entry : m_entries) {
        if (entry.Path == path) return &entry;
    }
    return nullptr;
}

const AssetEntry* AssetDatabase::Find(const std::string& path) const {
    for (const AssetEntry& entry : m_entries) {
        if (entry.Path == path) return &entry;
    }
    return nullptr;
}

AssetEntry* AssetDatabase::FindByName(const std::string& name) {
    for (AssetEntry& entry : m_entries) {
        if (entry.Name == name) return &entry;
    }
    return nullptr;
}

AssetEntry& AssetDatabase::Add(AssetType type, const std::string& name, const std::string& path,
                               const std::string& meta) {
    if (AssetEntry* existing = Find(path)) {
        existing->Type = type;
        existing->Name = name;
        existing->Meta = meta;
        return *existing;
    }
    AssetEntry entry;
    entry.Type = type;
    entry.Name = name;
    entry.Path = path;
    entry.Meta = meta;
    m_entries.push_back(std::move(entry));
    return m_entries.back();
}

void AssetDatabase::Remove(const std::string& path) {
    m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(),
                                   [&](const AssetEntry& entry) { return entry.Path == path; }),
                    m_entries.end());
}

} // namespace hx
