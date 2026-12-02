// Deep Zoom - pipes rendered frames straight into ffmpeg to make an H.264 MP4.
// Copyright (c) 2026 Tiny Moosh Games Inc. All rights reserved.
#include "app/VideoEncoder.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstring>
extern char** environ;
#endif

namespace dz {

std::string findOnPath(const std::string& program) {
    const char* path = std::getenv("PATH");
    if (!path) return {};
#ifdef _WIN32
    const char sep = ';';
    const std::string exe = program + ".exe";
#else
    const char sep = ':';
    const std::string exe = program;
#endif
    std::string dirs(path);
    size_t start = 0;
    while (start <= dirs.size()) {
        size_t end = dirs.find(sep, start);
        if (end == std::string::npos) end = dirs.size();
        std::string dir = dirs.substr(start, end - start);
        if (dir.size() >= 2 && dir.front() == '"' && dir.back() == '"') dir = dir.substr(1, dir.size() - 2);
        if (!dir.empty()) {
            std::error_code ec;
            const std::filesystem::path candidate = std::filesystem::path(dir) / exe;
            if (std::filesystem::is_regular_file(candidate, ec)) return candidate.string();
        }
        start = end + 1;
    }
    return {};
}

std::vector<std::string> ffmpegArguments(const std::string& outFile, int width, int height, double fps) {
    char size[32], rate[32];
    std::snprintf(size, sizeof(size), "%dx%d", width, height);
    std::snprintf(rate, sizeof(rate), "%g", fps);
    return {"-hide_banner", "-loglevel", "error", "-y",
            // input: raw RGBA frames on stdin
            "-f", "rawvideo", "-pix_fmt", "rgba", "-s", size, "-framerate", rate, "-i", "-",
            // output: H.264, high quality, plays everywhere, starts streaming before fully downloaded
            "-an", "-c:v", "libx264", "-preset", "medium", "-crf", "16", "-pix_fmt", "yuv420p",
            "-movflags", "+faststart", outFile};
}

struct VideoEncoder::Impl {
    std::mutex mutex;
    std::condition_variable hasWork, hasRoom, idle;
    std::deque<std::vector<std::uint8_t>> queue;
    bool closing = false;
    bool broken = false;
    bool writing = false;
    std::thread writer;
    std::thread errorReader;
    std::string ffmpegOutput;
    std::string outFile;
    bool started = false;
#ifdef _WIN32
    HANDLE stdinWrite = nullptr;
    HANDLE stderrRead = nullptr;
    PROCESS_INFORMATION process{};
#else
    int stdinFd = -1;   // our write end of ffmpeg's stdin
    int stderrFd = -1;  // our read end of ffmpeg's stdout+stderr
    pid_t pid = -1;
#endif

    bool writeAll(const std::vector<std::uint8_t>& data) {
#ifdef _WIN32
        size_t done = 0;
        while (done < data.size()) {
            DWORD written = 0;
            const DWORD chunk = static_cast<DWORD>(std::min<size_t>(data.size() - done, 1 << 24));
            if (!WriteFile(stdinWrite, data.data() + done, chunk, &written, nullptr) || written == 0) return false;
            done += written;
        }
        return true;
#else
        size_t done = 0;
        while (done < data.size()) {
            const ssize_t n = ::write(stdinFd, data.data() + done, data.size() - done);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;  // EPIPE: ffmpeg has stopped reading
            done += static_cast<size_t>(n);
        }
        return true;
#endif
    }

    void writeLoop() {
        for (;;) {
            std::vector<std::uint8_t> frame;
            {
                std::unique_lock<std::mutex> lock(mutex);
                hasWork.wait(lock, [this] { return closing || !queue.empty(); });
                if (queue.empty()) return;
                frame = std::move(queue.front());
                queue.pop_front();
                writing = true;
            }
            hasRoom.notify_one();
            const bool ok = broken ? false : writeAll(frame);
            {
                std::lock_guard<std::mutex> lock(mutex);
                writing = false;
                if (!ok) broken = true;
            }
            idle.notify_all();
            hasRoom.notify_all();
        }
    }
};

VideoEncoder::VideoEncoder() : impl_(std::make_unique<Impl>()) {}

VideoEncoder::~VideoEncoder() {
    if (impl_->started) {
        std::string ignored;
        finish(ignored);
    }
}

#ifdef _WIN32
namespace {
// Quotes one argument for the Windows command line (CommandLineToArgvW rules).
std::string quoteArg(const std::string& a) {
    if (!a.empty() && a.find_first_of(" \t\"") == std::string::npos) return a;
    std::string out = "\"";
    size_t backslashes = 0;
    for (char c : a) {
        if (c == '\\') {
            ++backslashes;
        } else if (c == '"') {
            out.append(backslashes * 2 + 1, '\\');
            out += '"';
            backslashes = 0;
        } else {
            out.append(backslashes, '\\');
            out += c;
            backslashes = 0;
        }
    }
    out.append(backslashes * 2, '\\');
    return out + "\"";
}
}  // namespace
#endif

bool VideoEncoder::start(const std::string& ffmpeg, const std::string& outFile, int width, int height, double fps,
                         std::string& error) {
    Impl& s = *impl_;
    s.outFile = outFile;
#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE stdinRead = nullptr, stderrWrite = nullptr;
    if (!CreatePipe(&stdinRead, &s.stdinWrite, &sa, 0) || !CreatePipe(&s.stderrRead, &stderrWrite, &sa, 0)) {
        error = "could not create pipes for ffmpeg";
        return false;
    }
    // Our ends must not be inherited, or ffmpeg would never see end-of-input.
    SetHandleInformation(s.stdinWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(s.stderrRead, HANDLE_FLAG_INHERIT, 0);

    std::string cmd = quoteArg(ffmpeg);
    for (const std::string& a : ffmpegArguments(outFile, width, height, fps)) cmd += " " + quoteArg(a);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = stdinRead;
    si.hStdOutput = stderrWrite;
    si.hStdError = stderrWrite;
    std::vector<char> mutableCmd(cmd.begin(), cmd.end());
    mutableCmd.push_back('\0');
    const BOOL ok = CreateProcessA(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                   nullptr, &si, &s.process);
    CloseHandle(stdinRead);
    CloseHandle(stderrWrite);
    if (!ok) {
        error = "could not start " + ffmpeg + " (Windows error " + std::to_string(GetLastError()) + ")";
        CloseHandle(s.stdinWrite);
        CloseHandle(s.stderrRead);
        return false;
    }
    s.errorReader = std::thread([&s] {
        char buf[4096];
        DWORD n = 0;
        while (ReadFile(s.stderrRead, buf, sizeof(buf), &n, nullptr) && n > 0) {
            std::lock_guard<std::mutex> lock(s.mutex);
            if (s.ffmpegOutput.size() < 64 * 1024) s.ffmpegOutput.append(buf, n);
        }
    });
#else
    // A dead ffmpeg must show up as a failed write, not kill us with SIGPIPE.
    std::signal(SIGPIPE, SIG_IGN);

    int inPipe[2], outPipe[2];
    if (::pipe(inPipe) != 0) {
        error = "could not create pipes for ffmpeg";
        return false;
    }
    if (::pipe(outPipe) != 0) {
        ::close(inPipe[0]);
        ::close(inPipe[1]);
        error = "could not create pipes for ffmpeg";
        return false;
    }
    // Our ends must not leak into ffmpeg, or it would never see end-of-input.
    ::fcntl(inPipe[1], F_SETFD, FD_CLOEXEC);
    ::fcntl(outPipe[0], F_SETFD, FD_CLOEXEC);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, inPipe[0], 0);
    posix_spawn_file_actions_adddup2(&actions, outPipe[1], 1);
    posix_spawn_file_actions_adddup2(&actions, outPipe[1], 2);
    posix_spawn_file_actions_addclose(&actions, inPipe[0]);
    posix_spawn_file_actions_addclose(&actions, outPipe[1]);

    // No shell involved, so spaces and quotes in file names need no escaping.
    const std::vector<std::string> args = ffmpegArguments(outFile, width, height, fps);
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(ffmpeg.c_str()));
    for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);

    const int rc = posix_spawnp(&s.pid, ffmpeg.c_str(), &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    ::close(inPipe[0]);
    ::close(outPipe[1]);
    if (rc != 0) {
        error = "could not start " + ffmpeg + " (" + std::strerror(rc) + ")";
        ::close(inPipe[1]);
        ::close(outPipe[0]);
        return false;
    }
    s.stdinFd = inPipe[1];
    s.stderrFd = outPipe[0];
    s.errorReader = std::thread([&s] {
        char buf[4096];
        for (;;) {
            const ssize_t n = ::read(s.stderrFd, buf, sizeof(buf));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            std::lock_guard<std::mutex> lock(s.mutex);
            if (s.ffmpegOutput.size() < 64 * 1024) s.ffmpegOutput.append(buf, static_cast<size_t>(n));
        }
    });
#endif
    s.writer = std::thread([&s] { s.writeLoop(); });
    s.started = true;
    return true;
}

bool VideoEncoder::push(std::vector<std::uint8_t> rgba) {
    Impl& s = *impl_;
    std::unique_lock<std::mutex> lock(s.mutex);
    s.hasRoom.wait(lock, [&s] { return s.queue.size() < 6 || s.broken; });
    if (s.broken) return false;
    s.queue.push_back(std::move(rgba));
    s.hasWork.notify_one();
    return true;
}

bool VideoEncoder::finish(std::string& error) {
    Impl& s = *impl_;
    if (!s.started) return false;
    s.started = false;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        s.closing = true;
    }
    s.hasWork.notify_all();
    s.writer.join();
    const bool broken = s.broken;

    int exitCode = 0;
#ifdef _WIN32
    CloseHandle(s.stdinWrite);  // end of input: ffmpeg finishes the file
    WaitForSingleObject(s.process.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(s.process.hProcess, &code);
    exitCode = static_cast<int>(code);
    s.errorReader.join();
    CloseHandle(s.stderrRead);
    CloseHandle(s.process.hProcess);
    CloseHandle(s.process.hThread);
#else
    ::close(s.stdinFd);  // end of input: ffmpeg finishes the file
    int status = 0;
    while (::waitpid(s.pid, &status, 0) < 0 && errno == EINTR) {}
    exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
    s.errorReader.join();
    ::close(s.stderrFd);
#endif

    std::error_code ec;
    const bool fileOk = std::filesystem::exists(s.outFile, ec) && std::filesystem::file_size(s.outFile, ec) > 0;
    if (exitCode != 0 || broken || !fileOk) {
        error = "ffmpeg failed (exit code " + std::to_string(exitCode) + ")";
        std::string msg = s.ffmpegOutput;
        while (!msg.empty() && (msg.back() == '\n' || msg.back() == '\r')) msg.pop_back();
        if (!msg.empty()) error += ":\n" + msg;
        else if (!fileOk) error += ": no video file was written";
        return false;
    }
    return true;
}

}  // namespace dz
