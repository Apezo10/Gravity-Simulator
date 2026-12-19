#pragma once
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

// Resolve assets against the running executable, never the working directory
// or the source checkout. Native APIs also handle launches through PATH.
inline std::filesystem::path executableDirectory() {
#ifdef _WIN32
    std::vector<wchar_t> buffer(512);
    for (;;) {
        const auto length = GetModuleFileNameW(nullptr, buffer.data(),
            static_cast<DWORD>(buffer.size()));
        if (!length) throw std::runtime_error("Could not locate the executable.");
        if (length < buffer.size())
            return std::filesystem::path(std::wstring(buffer.data(), length)).parent_path();
        buffer.resize(buffer.size() * 2);
    }
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size);
    if (_NSGetExecutablePath(buffer.data(), &size) != 0)
        throw std::runtime_error("Could not locate the executable.");
    return std::filesystem::canonical(buffer.data()).parent_path();
#elif defined(__linux__)
    return std::filesystem::read_symlink("/proc/self/exe").parent_path();
#else
#error Executable-relative asset lookup requires Windows, Linux, or macOS.
#endif
}

inline std::filesystem::path runtimeFontPath() {
    return executableDirectory() / "assets" / "tuffy.ttf";
}
