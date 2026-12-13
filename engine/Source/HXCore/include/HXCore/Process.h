#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace hx {

using ProcessOutputCallback = std::function<void(const std::string&)>;

// Runs a command line with stdout/stderr redirected. When onOutput is set,
// output lines are delivered while the process is still running.
bool RunProcess(const std::string& commandLine, uint32_t& exitCode, std::string* output = nullptr,
                const std::string& workingDirectory = {}, const ProcessOutputCallback& onOutput = {});

std::wstring Utf8ToWide(const std::string& text);
std::string WideToUtf8(const std::wstring& text);
std::string QuoteArgument(const std::string& argument);

} // namespace hx
