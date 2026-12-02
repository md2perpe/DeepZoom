// Deep Zoom - Mandelbrot and Julia explorer with smooth zoom and video export.
// Copyright (c) 2026 Tiny Moosh Games Inc. All rights reserved.
#include "app/AppCommon.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

// Dual-GPU laptops: the NVIDIA and AMD drivers read these exported values to
// decide which GPU an OpenGL program runs on. Without them Windows usually
// picks the power-saving integrated GPU. They are variables, not constants,
// so --gpu integrated can clear them before the first context is created.
extern "C" {
#ifdef _WIN32
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
#endif
}

namespace dz {

void applyGpuPreference(GpuPreference pref) {
#ifdef _WIN32
    const bool discrete = pref != GpuPreference::Integrated;
    NvOptimusEnablement = discrete ? 1 : 0;
    AmdPowerXpressRequestHighPerformance = discrete ? 1 : 0;
#else
    (void)pref;
#endif
}

const char* gpuPreferenceName(GpuPreference pref) {
    switch (pref) {
        case GpuPreference::Discrete: return "discrete";
        case GpuPreference::Integrated: return "integrated";
        default: return "auto (discrete preferred)";
    }
}

std::string executableDir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return std::filesystem::path(buf).parent_path().string();
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);  // fails, but reports the needed buffer size
    std::string buf(size, '\0');
    if (size > 0 && _NSGetExecutablePath(buf.data(), &size) == 0) {
        std::error_code ec;
        const auto p = std::filesystem::canonical(buf.c_str(), ec);  // resolves symlinks and "../"
        if (!ec) return p.parent_path().string();
    }
#elif defined(__linux__)
    std::error_code ec;
    const auto p = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec) return p.parent_path().string();
#endif
    return std::filesystem::current_path().string();
}

}  // namespace dz

int main(int argc, char** argv) {
    using namespace dz;
    std::vector<std::string> args(argv + 1, argv + argc);
    const OptionsResult parsed = parseOptions(args);
    if (!parsed.ok) {
        std::fprintf(stderr, "deepzoom: %s\n", parsed.error.c_str());
        return 2;
    }
    const Options& o = parsed.options;
    applyGpuPreference(o.gpu);

    try {
        switch (o.mode) {
            case Mode::Help: std::printf("%s", usageText().c_str()); return 0;
            case Mode::Version:
                std::printf("Deep Zoom %s%s%s%s\n%s\n", DEEPZOOM_VERSION, DEEPZOOM_BUILD_LABEL[0] ? " (" : "",
                            DEEPZOOM_BUILD_LABEL, DEEPZOOM_BUILD_LABEL[0] ? ")" : "", kCopyright);
                return 0;
            case Mode::Check: return runCheck(o);
            case Mode::Render: return runRender(o);
            case Mode::Still: return runStill(o);
            case Mode::FindMinibrot: return runFindMinibrot(o);
            case Mode::Interactive:
            case Mode::UiTest: return runInteractive(o);
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "deepzoom: %s\n", e.what());
        return 1;
    }
    return 0;
}
