#pragma once

#include <cstdint>
#include <string>

namespace hx::Platform {

void Init();
void Shutdown();

std::string ExecutablePath();
std::string ExecutableDir();

void SleepMs(uint32_t milliseconds);
uint64_t Ticks();
uint64_t TicksPerSecond();

void* LoadLibrary(const char* path);
void* GetProcAddress(void* module, const char* name);
void FreeLibrary(void* module);

bool IsDebuggerPresent();
void DebugBreak();

std::string ComputerName();

} // namespace hx::Platform
