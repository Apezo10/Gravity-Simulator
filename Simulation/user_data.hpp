#pragma once
#include <cstdlib>
#include <filesystem>
#include <stdexcept>

// Explicit inputs keep platform policy testable without changing process state.
inline std::filesystem::path userDataDirectoryFor(const std::filesystem::path& home,
                                                  const std::filesystem::path& localAppData,
                                                  const std::filesystem::path& xdgDataHome) {
#ifdef _WIN32
    (void)xdgDataHome;
    if (localAppData.is_absolute())
        return localAppData / "GravitySim";
    if (home.is_absolute())
        return home / "AppData" / "Local" / "GravitySim";
#elif defined(__APPLE__)
    (void)localAppData;
    (void)xdgDataHome;
    if (home.is_absolute())
        return home / "Library" / "Application Support" / "GravitySim";
#else
    (void)localAppData;
    if (xdgDataHome.is_absolute())
        return xdgDataHome / "GravitySim";
    if (home.is_absolute())
        return home / ".local" / "share" / "GravitySim";
#endif
    throw std::runtime_error("Could not locate user data. Set a home directory or use --portable.");
}

inline std::filesystem::path userDataDirectory() {
#ifdef _WIN32
    const auto* home = _wgetenv(L"USERPROFILE");
    const auto* local = _wgetenv(L"LOCALAPPDATA");
    return userDataDirectoryFor(home ? home : L"", local ? local : L"", {});
#else
    const auto* home = std::getenv("HOME");
    const auto* xdg = std::getenv("XDG_DATA_HOME");
    return userDataDirectoryFor(home ? home : "", {}, xdg ? xdg : "");
#endif
}

inline std::filesystem::path saveDataDirectory(const std::filesystem::path& executable,
                                               bool portable, bool portableMarker) {
    return portable || portableMarker ? executable : userDataDirectory();
}
