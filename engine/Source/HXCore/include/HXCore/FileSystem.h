#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hx::FileSystem {

void SetAssetManager(void* assetManager);
std::string Join(const std::string& a, const std::string& b);
std::string Normalize(const std::string& path);
bool Exists(const std::string& path);

std::vector<uint8_t> ReadBinary(const std::string& path);
std::string ReadText(const std::string& path);
bool WriteBinary(const std::string& path, const void* data, size_t size);
bool WriteText(const std::string& path, const std::string& text);

std::string ExecutableDir();

} // namespace hx::FileSystem
