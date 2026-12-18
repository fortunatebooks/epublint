#include "resources.hpp"
#include <cerrno>
#include <cstring>
#include <filesystem>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace lint {
namespace {
[[noreturn]] void input_error(const char* message, View name = {}) {
    throw Stop{"LINT-002", message, std::string(name.substr(0, 1024))};
}

constexpr size_t block_size = 64 * KiB;
constexpr auto changed = "A resource changed during validation. Retry with a stable copy.";
constexpr auto unsafe =
    "Use regular files and directories only. Links and special files are not supported.";

#if !defined(__EMSCRIPTEN__)
namespace fs = std::filesystem;

fs::path native(View name) {
    return fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(name.data()), name.size()));
}

#ifdef _WIN32
// Use extended paths for long draft names. Resolve relative components and
// normalize slashes before adding the prefix (Win32 skips both afterwards).
fs::path windows_root(const fs::path& path) {
    auto absolute = fs::absolute(path).lexically_normal().make_preferred();
    const auto& name = absolute.native();
    if (name.starts_with(L"\\\\?\\") || name.starts_with(L"\\\\.\\")) return absolute;
    if (name.starts_with(L"\\\\")) return fs::path(L"\\\\?\\UNC\\" + name.substr(2));
    return fs::path(L"\\\\?\\" + name);
}

constexpr bool cloud_file(DWORD tag) {
    // Cloud Files uses the same tag with a four-bit variant. Never follow
    // the name-surrogate tags used for symlinks and junctions.
    return (tag & ~DWORD(0x0000f000)) == IO_REPARSE_TAG_CLOUD;
}

static_assert(cloud_file(IO_REPARSE_TAG_CLOUD) && cloud_file(IO_REPARSE_TAG_CLOUD_1));
static_assert(!cloud_file(IO_REPARSE_TAG_SYMLINK) && !cloud_file(IO_REPARSE_TAG_MOUNT_POINT));

struct Handle {
    HANDLE value;

    explicit Handle(const fs::path& name, bool directory)
        : value(CreateFileW(name.c_str(), directory ? FILE_READ_ATTRIBUTES : GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_OPEN_NO_RECALL |
                                (directory ? FILE_FLAG_BACKUP_SEMANTICS : 0),
                            nullptr)) {
        if (value == INVALID_HANDLE_VALUE) input_error("Could not open a publication resource.");
    }

    Handle(const Handle&) = delete;

    ~Handle() { CloseHandle(value); }

    BY_HANDLE_FILE_INFORMATION info(bool directory) const {
        BY_HANDLE_FILE_INFORMATION s{};
        if (!GetFileInformationByHandle(value, &s)) input_error("Cannot inspect the publication folder.");
        if (s.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            FILE_ATTRIBUTE_TAG_INFO tag{};
            if (!GetFileInformationByHandleEx(value, FileAttributeTagInfo, &tag, sizeof tag) ||
                !cloud_file(tag.ReparseTag))
                input_error(unsafe);
        }
        if (s.dwFileAttributes &
            (FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_RECALL_ON_OPEN))
            input_error("Keep the draft on this device or choose a fully downloaded folder.");
        if (GetFileType(value) != FILE_TYPE_DISK || (!directory && s.nNumberOfLinks != 1) ||
            ((s.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) != directory)
            input_error(unsafe);
        return s;
    }

    std::wstring resolved() const {
        auto n = GetFinalPathNameByHandleW(value, nullptr, 0, FILE_NAME_NORMALIZED);
        if (!n) input_error("Cannot resolve the publication path.");
        std::wstring result(n, 0);
        auto used = GetFinalPathNameByHandleW(value, result.data(), n, FILE_NAME_NORMALIZED);
        if (!used || used >= n) input_error(changed);
        result.resize(used);
        return result;
    }
};

u64 pair64(DWORD hi, DWORD lo) {
    return (u64(hi) << 32) | lo;
}
#else
class Descriptor {
    int value_ = -1;

  public:
    explicit Descriptor(int fd) : value_(fd) {
        if (fd < 0) input_error("Cannot open a resource without following links.");
    }

    Descriptor(const Descriptor&) = delete;

    ~Descriptor() {
        if (value_ >= 0) close(value_);
    }

    int get() const { return value_; }
};

constexpr int directory_flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;

u64 modified(const struct stat& st) {
#ifdef __APPLE__
    auto stamp = st.st_mtimespec;
#else
    auto stamp = st.st_mtim;
#endif
    return u64(stamp.tv_sec) * 1000000000 + u64(stamp.tv_nsec);
}
#endif
#endif
} // namespace

Resources::Member& Resources::add(View name, u64 size, View data) {
    if (name.size() > max_token || name.size() > 16 * MiB - path_bytes_ || items.size() >= max_entries)
        limit("Too many or oversized resource names.", name);
    if (size > 256 * MiB || size > 2048ULL * MiB - bytes_)
        limit("Resources exceed the per-entry or total byte budget.", name);
    if (name.empty() || name.ends_with('/')) input_error("Expected a relative resource file name.", name);
    path_bytes_ += name.size();
    bytes_ += size;
    return items.emplace_back(Member{std::string(name), u32(size), data});
}

Resources::Resources(const epublint_resource* sources, size_t count) {
    if (!sources && count) input_error("Missing resource list.");
    if (count > max_entries) limit("Too many resources.");
    items.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const auto& r = sources[i];
        if (!r.path || (!r.data && r.size)) input_error("Missing resource path or data.");
        size_t length = 0;
        while (length <= max_token && r.path[length]) ++length;
        auto& item = add(View(r.path, length), r.size);
        item.bytes = View(r.size ? static_cast<const char*>(r.data) : "", r.size);
    }
    std::sort(items.begin(), items.end(), [](auto& a, auto& b) { return a.path < b.path; });
}

#if !defined(__EMSCRIPTEN__)
struct Resources::Root {
#ifdef _WIN32
    fs::path base;
    Handle directory;
    std::wstring prefix;

    explicit Root(const fs::path& path) : base(windows_root(path)), directory(base, true) {
        directory.info(true);
        prefix = directory.resolved();
        if (!prefix.ends_with(L'\\')) prefix += L'\\';
    }

    void within(const Handle& handle) const {
        if (!handle.resolved().starts_with(prefix)) input_error(unsafe);
    }
#else
    Descriptor directory;

    explicit Root(const fs::path& path) : directory(open(path.c_str(), directory_flags)) {}
#endif
};
#endif

Resources::Resources(const char* directory) {
#ifdef __EMSCRIPTEN__
    (void)directory;
    input_error("Folder checks require a native build.");
#else
    if (!directory || !*directory || !utf8(directory)) input_error("Expected a UTF-8 folder path.");
    auto path = native(directory);
    while (path != path.root_path() && (path.filename().empty() || path.filename() == "."))
        path = path.parent_path();
    if (path.empty()) path = ".";
    root_ = std::make_shared<Root>(path);
#ifdef _WIN32
    // Check reparse points before descent, and resolve each open handle
    // against the selected root before reading any data from it.
    for (auto it = fs::recursive_directory_iterator(root_->base); it != fs::recursive_directory_iterator{};
         ++it) {
        if (++nodes_ > max_entries || it.depth() >= 128)
            limit("Publication folder exceeds traversal limits.");
        const auto& entry = it->path();
        auto attr = GetFileAttributesW(entry.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) input_error(unsafe);
        bool dir = (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
        Handle handle(entry, dir);
        auto s = handle.info(dir);
        root_->within(handle);
        if (dir) {
            if (it.depth() + 1 >= 128) limit("Publication folder exceeds nesting limits.");
            continue;
        }
        auto u8 = entry.lexically_relative(root_->base).generic_u8string();
        auto& item = add(View(reinterpret_cast<const char*>(u8.data()), u8.size()),
                         pair64(s.nFileSizeHigh, s.nFileSizeLow));
        item.device = s.dwVolumeSerialNumber;
        item.file = pair64(s.nFileIndexHigh, s.nFileIndexLow);
        item.stamp = pair64(s.ftLastWriteTime.dwHighDateTime, s.ftLastWriteTime.dwLowDateTime);
    }
#else
    // Resolve each component from an open directory descriptor. Never turn
    // the archive paths in a manifest into filesystem lookups.
    auto walk = [&](auto& self, int fd, std::string& prefix, size_t depth) -> void {
        if (fd < 0) input_error("Cannot open a publication folder without following links.");
        DIR* opened = fdopendir(fd);
        if (!opened) {
            close(fd);
            input_error("Cannot enumerate the publication folder.");
        }
        auto finish = [](DIR* d) { closedir(d); };
        std::unique_ptr<DIR, decltype(finish)> dir(opened, finish);
        if (depth >= 128) limit("Publication folder exceeds nesting limits.");
        for (;;) {
            errno = 0;
            auto entry = readdir(dir.get());
            if (!entry) {
                if (errno) input_error("Cannot enumerate the publication folder.");
                break;
            }
            View name(entry->d_name);
            if (name == "." || name == "..") continue;
            if (++nodes_ > max_entries) limit("Publication folder exceeds entry limits.");
            auto saved = prefix.size();
            prefix.append(name);
            if (prefix.size() > max_token) limit("Resource path exceeds 8192 bytes.");
            struct stat s{};
            if (fstatat(fd, entry->d_name, &s, AT_SYMLINK_NOFOLLOW)) input_error(changed, prefix);
            if (S_ISDIR(s.st_mode)) {
                prefix += '/';
                self(self, openat(fd, entry->d_name, directory_flags), prefix, depth + 1);
            } else if (S_ISREG(s.st_mode) && s.st_nlink == 1) {
                auto& item = add(prefix, u64(s.st_size));
                item.device = u64(s.st_dev);
                item.file = u64(s.st_ino);
                item.stamp = modified(s);
            } else {
                input_error(unsafe, prefix);
            }
            prefix.resize(saved);
        }
    };
    std::string prefix;
    walk(walk, openat(root_->directory.get(), ".", directory_flags), prefix, 0);
#endif
    std::sort(items.begin(), items.end(), [](auto& a, auto& b) { return a.path < b.path; });
#endif
}

View Resources::load(size_t index, Scratch& scratch, const Archive::Consumer* sink, size_t maximum) const {
    auto& item = items[index];
    const auto length = std::min<size_t>(maximum, item.size);
    if (!root_) {
        auto bytes = item.bytes.substr(0, length);
        if (sink) (*sink)(bytes);
        return bytes;
    }
#ifdef __EMSCRIPTEN__
    (void)scratch;
    input_error("Folder checks require a native build.");
#else
#ifdef _WIN32
    Handle file((root_->base / native(item.path)).make_preferred(), false);
    root_->within(file);
    auto check = [&] {
        auto s = file.info(false);
        if (s.dwVolumeSerialNumber != item.device ||
            pair64(s.nFileIndexHigh, s.nFileIndexLow) != item.file ||
            pair64(s.nFileSizeHigh, s.nFileSizeLow) != item.size ||
            pair64(s.ftLastWriteTime.dwHighDateTime, s.ftLastWriteTime.dwLowDateTime) != item.stamp)
            input_error(changed, item.path);
    };
#else
    int parent = root_->directory.get();
    size_t start = 0;
    std::optional<Descriptor> dir;
    for (;;) {
        auto slash = item.path.find('/', start);
        if (slash == std::string::npos) break;
        auto part = item.path.substr(start, slash - start);
        dir.emplace(openat(parent, part.c_str(), directory_flags));
        parent = dir->get();
        start = slash + 1;
    }
    Descriptor file(
        openat(parent, item.path.c_str() + start, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    auto check = [&] {
        struct stat s{};
        if (fstat(file.get(), &s) || !S_ISREG(s.st_mode) || s.st_nlink != 1 ||
            u64(s.st_dev) != item.device || u64(s.st_ino) != item.file || u64(s.st_size) != item.size ||
            modified(s) != item.stamp)
            input_error(changed, item.path);
    };
#endif
    check();
    auto capacity = sink ? std::min(block_size, length) : length;
    auto buffer = scratch.acquire(capacity);
    size_t offset = 0;
    do {
        auto n = std::min(capacity, length - offset);
        size_t used = 0;
        while (used < n) {
#ifdef _WIN32
            DWORD bytes = 0;
            if (!ReadFile(file.value, buffer + used, DWORD(n - used), &bytes, nullptr) || !bytes)
                input_error(changed, item.path);
#else
            auto bytes = ::read(file.get(), buffer + used, n - used);
            if (bytes < 0 && errno == EINTR) continue;
            if (bytes <= 0) input_error(changed, item.path);
#endif
            used += size_t(bytes);
        }
        if (sink) (*sink)(View(buffer, n));
        offset += n;
    } while (offset < length);
    check();
    return sink ? View{} : View(buffer, length);
#endif
}
} // namespace lint
