// SPDX-License-Identifier: GPL-3.0-only
// Host-side storage, NOT part of the plug-in ABI. Only use on explicit saves,
// off the audio thread. Resolving a location is pure and never creates files.
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#include <sys/vfs.h>
#endif
#endif

namespace ayaori::portable {
namespace fs = std::filesystem;
enum class Kind { Presets, Files, Media };

namespace detail {
inline constexpr auto badName = "Choose a simple file name without path characters or a reserved device name.";
inline constexpr auto unsafe = "Use a local folder outside C: and plug-in packages, without shortcuts or linked directories.";
inline constexpr auto blocked = "This location is not writable. Move the installation or choose a writable data folder outside C:.";
inline constexpr auto conflict = "This name is already in use. Choose a new name. No file was replaced.";
inline constexpr auto failed = "Could not finish saving in this folder. No existing file was replaced.";
inline void require(bool ok, const char* text) {
    if (!ok) throw std::runtime_error(text);
}
inline std::string utf8(const fs::path& path) {
    auto u = path.u8string();
    return {reinterpret_cast<const char*>(u.data()), u.size()};
}
inline std::string lower(std::string text) {
    for (auto& c : text) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return text;
}
inline bool safeName(std::string_view name) {
    if (name.empty() || name.size() > 200 || name.front() == '.' || name.front() == ' ' ||
        name.back() == '.' || name.back() == ' ' || name.find_first_of("\\/:*?\"<>|") != name.npos) return false;
    for (unsigned char c : name) if (c < 32 || c == 127) return false;
    auto stem = lower(std::string(name.substr(0, name.find('.'))));
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    if (stem == "con" || stem == "nul" || stem == "prn" || stem == "aux" ||
        stem == "conout$" || stem == "conin$" || stem == "clock$") return false;
    if (stem.starts_with("lpt") || stem.starts_with("com")) {
        const auto n = stem.substr(3);
        if ((n.size() == 1 && n[0] >= '0' && n[0] <= '9') ||
            n == "\xc2\xb9" || n == "\xc2\xb2" || n == "\xc2\xb3") return false;
    }
    return true;
}
inline bool identifier(const std::string& id) {
    if (!safeName(id) || id.size() > 127 || id.find('.') == id.npos) return false;
    bool initial = true;
    for (char c : id) {
        if (c == '.' && !initial) initial = true;
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c == '-' && !initial)) initial = false;
        else return false;
    }
    return !initial;
}
// Also exercised on Linux: never interpret a drive-relative spelling, device
// namespace, UNC or alternate data stream as a writable Windows location.
inline bool windowsDrive(std::string_view s) {
    if (s.size() < 3 || s[1] != ':' || (s[2] != '/' && s[2] != '\\') ||
        s.find(':', 2) != s.npos) return false;
    const auto c = s[0];
    return ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) && c != 'C' && c != 'c';
}
inline void parentPolicy(const fs::path& parent) {
    auto text = utf8(parent);
    require(parent.is_absolute() && text.size() < 4096 && text.find('\0') == text.npos, unsafe);
#ifdef _WIN32
    require(windowsDrive(text), unsafe);
#else
    require(!text.starts_with("//") && text.find('\\') == text.npos && text.find(':') == text.npos, unsafe);
    auto path = lower(utf8(parent.lexically_normal()) + "/");
    require(!path.starts_with("/mnt/c/") && !path.starts_with("/cygdrive/c/"), unsafe);
#endif
    for (const auto& part : parent.relative_path()) {
        auto n = lower(utf8(part));
        if (n.empty()) continue;
        require(n != "." && n != ".." && !n.ends_with(".ayplug") &&
                !n.ends_with(".vst3") && !n.ends_with(".clap"), unsafe);
#ifdef _WIN32
        require(n.back() != ' ' && n.back() != '.' && n.find_first_of("*?\"<>|") == n.npos, unsafe);
#endif
    }
}
inline std::string stageName() {
    static std::atomic<unsigned long long> serial{};
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return ".ayaori-" + std::to_string(stamp) + "-" +
           std::to_string(serial.fetch_add(1, std::memory_order_relaxed)) + ".tmp";
}

#ifdef _WIN32
struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE h) : value(h) {}
    Handle(Handle&& h) noexcept : value(h.value) { h.value = INVALID_HANDLE_VALUE; }
    Handle(const Handle&) = delete;
    ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};
// Hold the complete ancestry without delete sharing until publication. Reject
// junctions, mounted folders, SUBST aliases and a second letter for C:'s volume.
class Directory {
    fs::path dir;
    std::vector<Handle> ancestors;
    void enter(const fs::path& path, bool make) {
        if (make && !CreateDirectoryW(path.c_str(), nullptr)) require(GetLastError() == ERROR_ALREADY_EXISTS, blocked);
        Handle h(CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                            OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        require(h.value != INVALID_HANDLE_VALUE, blocked);
        BY_HANDLE_FILE_INFORMATION info{};
        require(GetFileInformationByHandle(h.value, &info) &&
                (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT), unsafe);
        ancestors.emplace_back(std::move(h));
        dir = path;
    }
public:
    Directory(const fs::path& parent, const fs::path& relative, bool make) {
        parentPolicy(parent);
        auto root = parent.root_path().make_preferred();
        const auto type = GetDriveTypeW(root.c_str());
        require(type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK, unsafe);
        wchar_t target[MAX_PATH]{}, system[MAX_PATH]{};
        require(GetVolumeNameForVolumeMountPointW(root.c_str(), target, MAX_PATH) &&
                GetVolumeNameForVolumeMountPointW(L"C:\\", system, MAX_PATH) && _wcsicmp(target, system) != 0, unsafe);
        require((parent / relative).native().size() < MAX_PATH - 48, blocked);
        enter(root, false);
        for (const auto& p : parent.relative_path()) if (!p.empty()) enter(dir / p, false);
        for (const auto& p : relative) enter(dir / p, make);
    }
    void publish(const fs::path& leaf, std::span<const unsigned char> data) const {
        auto dest = (dir / leaf).make_preferred();
        require(dest.native().size() < MAX_PATH, badName);
        auto tmp = dir / stageName();
        Handle f(CreateFileW(tmp.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        require(f.value != INVALID_HANDLE_VALUE, blocked);
        try {
            DWORD written = 0;
            require(WriteFile(f.value, data.data(), DWORD(data.size()), &written, nullptr) &&
                    written == data.size() && FlushFileBuffers(f.value), failed);
            // Rename the open file by handle; never close and re-open a temp
            // path or permit a race to replace an existing destination.
            const DWORD bytes = DWORD(dest.native().size() * sizeof(wchar_t));
            alignas(FILE_RENAME_INFO) unsigned char storage[sizeof(FILE_RENAME_INFO) + MAX_PATH * sizeof(wchar_t)]{};
            auto* info = reinterpret_cast<FILE_RENAME_INFO*>(storage);
            info->ReplaceIfExists = FALSE;
            info->FileNameLength = bytes;
            std::memcpy(info->FileName, dest.c_str(), bytes);
            if (!SetFileInformationByHandle(f.value, FileRenameInfo, info, sizeof(FILE_RENAME_INFO) + bytes)) {
                auto error = GetLastError();
                throw std::runtime_error(error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS ? conflict : failed);
            }
        } catch (...) {
            FILE_DISPOSITION_INFO drop{TRUE};
            SetFileInformationByHandle(f.value, FileDispositionInfo, &drop, sizeof drop);
            throw;
        }
    }
};
#else
class Directory {
    int fd = -1;
    void enter(const fs::path& part, bool make) {
        if (make && ::mkdirat(fd, part.c_str(), 0700) != 0) require(errno == EEXIST, blocked);
        const int next = ::openat(fd, part.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        require(next >= 0, errno == ELOOP || errno == ENOTDIR ? unsafe : blocked);
        ::close(fd);
        fd = next;
#if defined(__linux__)
        struct statfs info{};
        // Direct remote shares are not local portable storage.
        require(!::fstatfs(fd, &info) && info.f_type != 0x6969 && info.f_type != 0x517b &&
                static_cast<unsigned long>(info.f_type) != 0xff534d42UL &&
                static_cast<unsigned long>(info.f_type) != 0xfe534d42UL, unsafe);
#endif
    }
    void writable() const {
        struct stat mode{};
        require(::fstat(fd, &mode) == 0 && (mode.st_mode & 0222), blocked);
    }
public:
    Directory(const Directory&) = delete;
    Directory(const fs::path& parent, const fs::path& relative, bool make) {
        parentPolicy(parent);
        fd = ::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        require(fd >= 0, blocked);
        try {
            for (const auto& p : parent.relative_path()) if (!p.empty()) enter(p, false);
            for (const auto& p : relative) {
                if (make) writable();
                enter(p, make);
            }
            if (make) writable();
        } catch (...) {
            ::close(fd);
            throw;
        }
    }
    ~Directory() { ::close(fd); }
    void publish(const fs::path& leaf, std::span<const unsigned char> data) const {
        auto tmp = stageName();
        int file = ::openat(fd, tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        require(file >= 0, blocked);
        try {
            while (!data.empty()) {
                auto n = ::write(file, data.data(), data.size());
                if (n < 0 && errno == EINTR) continue;
                require(n > 0, failed);
                data = data.subspan(size_t(n));
            }
            require(::fsync(file) == 0, failed);
            auto result = ::close(file);
            file = -1;
            require(result == 0, failed);
            // renameat2 supports FAT/exFAT removable drives without hard links.
#if defined(__linux__) && defined(SYS_renameat2)
            if (::syscall(SYS_renameat2, fd, tmp.c_str(), fd, leaf.c_str(), 1 /* RENAME_NOREPLACE */) == 0) return;
            require(errno == ENOSYS || errno == EINVAL || errno == EOPNOTSUPP, errno == EEXIST ? conflict : failed);
#endif
            if (::linkat(fd, tmp.c_str(), fd, leaf.c_str(), 0) != 0)
                throw std::runtime_error(errno == EEXIST ? conflict : failed);
            ::unlinkat(fd, tmp.c_str(), 0);
        } catch (...) {
            if (file >= 0) ::close(file);
            ::unlinkat(fd, tmp.c_str(), 0);
            throw;
        }
    }
};
#endif
} // namespace detail

class Location {
    fs::path base, layout;
    Location(fs::path parent, fs::path tree) : base(std::move(parent)), layout(std::move(tree)) {}
    fs::path relative(Kind k) const {
        return layout / (k == Kind::Presets ? "Presets" : k == Kind::Media ? "media" : "Files");
    }
public:
    // Pass verified host metadata, not an arbitrary path supplied by a preset.
    static Location external(const fs::path& package, const std::string& id) {
        detail::require(package.is_absolute() && package.extension() == ".ayplug" &&
                        detail::safeName(detail::utf8(package.filename())) && detail::identifier(id), detail::unsafe);
        auto name = package.filename();
        name += ".data";
        return {package.parent_path(), name / id};
    }
    static Location builtin(const fs::path& appDir, const std::string& id) {
        detail::require(detail::identifier(id), detail::unsafe);
        return {appDir, fs::path("Ayaori.data") / "Plugins" / id};
    }
    // A one-session, explicit user choice only. It never mutates the default.
    Location at(const fs::path& chosen) const { return {chosen, layout}; }
    fs::path directory(Kind k = Kind::Presets) const { return base / relative(k); }
    fs::path parent() const { return base; }
    bool present(Kind k = Kind::Presets) const {
        try { detail::Directory check(base, relative(k), false); return true; }
        catch (...) { return false; }
    }
    void checkBase() const { detail::Directory check(base, {}, false); }
    // Call only for an explicitly requested, validated portable media export.
    // The returned root is for MediaStore::persist, not a path from a preset.
    fs::path prepareMediaRoot() const {
        detail::Directory checked(base, relative(Kind::Media), true);
        return directory(Kind::Media).parent_path();
    }
    fs::path file(Kind k, const fs::path& name) const {
        detail::require(name == name.filename() && detail::safeName(detail::utf8(name)), detail::badName);
        if (k == Kind::Media) {
            const auto leaf = detail::utf8(name);
            detail::require(leaf.size() == 68 && leaf.ends_with(".bin") &&
                std::all_of(leaf.begin(), leaf.begin() + 64, [](char c){
                    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                }), detail::badName);
        }
        return directory(k) / name;
    }
    fs::path saveNew(Kind k, const fs::path& name, std::span<const unsigned char> data) const {
        detail::require(k != Kind::Media, "Publish validated media through the host media store.");
        auto final = file(k, name);
        detail::require(!data.empty() && data.size() <= 512u * 1024u * 1024u, "Invalid preset or auxiliary file size.");
        detail::Directory folder(base, relative(k), true);
        folder.publish(name, data);
        return final;
    }
};
} // namespace ayaori::portable
