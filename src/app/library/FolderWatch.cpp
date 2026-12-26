#include "app/library/FolderWatch.h"

#include <QMetaObject>

#include <mutex>
#include <optional>
#include <string_view>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <winioctl.h>

#include <array>
#include <vector>
#endif

namespace atlas::app {

struct FolderWatch::Watched final {
    std::string id;
    std::filesystem::path path;
    std::mutex mutex;
    FolderWatch* owner{};
#ifdef _WIN32
    HANDLE ended{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    ~Watched() { CloseHandle(ended); }
#endif

    void tell(void (FolderWatch::*signal)(const QString&)) {
        const std::scoped_lock lock{mutex};
        if (owner == nullptr) return;
        QMetaObject::invokeMethod(owner, [to = owner, signal, folder = QString::fromStdString(id)] { emit (to->*signal)(folder); },
                                  Qt::QueuedConnection);
    }
};

#ifdef _WIN32
namespace {

constexpr DWORD kLookAgainMs = 30'000;

// Whether a folder may be held open: not on a drive that can be pulled out.
[[nodiscard]] bool staysConnected(const std::filesystem::path& folder) {
    std::array<wchar_t, MAX_PATH + 1> volume{};
    if (!GetVolumePathNameW(folder.c_str(), volume.data(), static_cast<DWORD>(volume.size()))) return false;
    const UINT type = GetDriveTypeW(volume.data());
    if (type == DRIVE_REMOTE) return true;
    if (type != DRIVE_FIXED) return false;
    if (volume[1] != L':') return true; // a volume mounted in a folder
    const std::wstring device = std::wstring{L"\\\\.\\"} + volume[0] + L":";
    const HANDLE drive = CreateFileW(device.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (drive == INVALID_HANDLE_VALUE) return true;
    STORAGE_PROPERTY_QUERY query{};
    query.PropertyId = StorageDeviceProperty;
    query.QueryType = PropertyStandardQuery;
    alignas(STORAGE_DEVICE_DESCRIPTOR) std::array<std::byte, 1024> answer{};
    DWORD size = 0;
    const bool known = DeviceIoControl(drive, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof query, answer.data(),
                                       static_cast<DWORD>(answer.size()), &size, nullptr) != 0;
    CloseHandle(drive);
    if (!known) return true;
    const auto bus = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(answer.data())->BusType;
    return bus != BusTypeUsb && bus != BusType1394 && bus != BusTypeSd && bus != BusTypeMmc;
}

[[nodiscard]] HANDLE openFolder(const std::filesystem::path& folder) {
    return CreateFileW(folder.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
}

// One kind of change: files are told by their names, folders in a list of their own.
class Listener final {
public:
    Listener(const std::filesystem::path& folder, DWORD kinds, bool pdfOnly)
        : folder_{openFolder(folder)}, kinds_{kinds}, pdfOnly_{pdfOnly} {
        request_.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }
    ~Listener() {
        if (waiting_) {
            CancelIoEx(folder_, &request_);
            DWORD size = 0;
            GetOverlappedResult(folder_, &request_, &size, TRUE); // the buffer is in use until then
        }
        if (folder_ != INVALID_HANDLE_VALUE) CloseHandle(folder_);
        CloseHandle(request_.hEvent);
    }
    Listener(const Listener&) = delete;
    Listener& operator=(const Listener&) = delete;

    [[nodiscard]] HANDLE event() const { return request_.hEvent; }
    [[nodiscard]] bool listen() {
        ResetEvent(request_.hEvent);
        waiting_ = folder_ != INVALID_HANDLE_VALUE
            && ReadDirectoryChangesW(folder_, buffer_.data(), static_cast<DWORD>(buffer_.size() * sizeof(DWORD)), TRUE, kinds_, nullptr,
                                     &request_, nullptr) != 0;
        return waiting_;
    }
    // What the event was about; nothing when the folder cannot be read any more.
    [[nodiscard]] std::optional<bool> matters() {
        DWORD size = 0;
        waiting_ = false;
        if (!GetOverlappedResult(folder_, &request_, &size, FALSE)) return std::nullopt;
        if (!pdfOnly_ || size == 0) return true; // 0: more changes than fit
        const auto* at = reinterpret_cast<const std::byte*>(buffer_.data());
        for (;;) {
            const auto* change = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(at);
            const std::wstring_view name{change->FileName, change->FileNameLength / sizeof(wchar_t)};
            if (name.size() > 4 && CompareStringOrdinal(name.data() + name.size() - 4, 4, L".pdf", 4, TRUE) == CSTR_EQUAL) return true;
            if (change->NextEntryOffset == 0) return false;
            at += change->NextEntryOffset;
        }
    }

private:
    HANDLE folder_{INVALID_HANDLE_VALUE};
    DWORD kinds_{};
    bool pdfOnly_{};
    bool waiting_{};
    OVERLAPPED request_{};
    std::vector<DWORD> buffer_ = std::vector<DWORD>(16 * 1024); // 64 KB, the most a network folder takes
};

} // namespace

void FolderWatch::run(const std::shared_ptr<Watched>& folder) {
    std::optional<bool> reached;
    const auto pause = [&](DWORD ms) { return WaitForSingleObject(folder->ended, ms) == WAIT_TIMEOUT; };
    do {
        const HANDLE there = openFolder(folder->path);
        if (there == INVALID_HANDLE_VALUE) {
            if (reached.value_or(true)) folder->tell(&FolderWatch::unreachable);
            reached = false;
            continue;
        }
        CloseHandle(there);
        if (!staysConnected(folder->path)) {
            if (!reached.value_or(false)) folder->tell(&FolderWatch::changed);
            reached = true;
            continue;
        }
        Listener files{folder->path, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE, true};
        Listener folders{folder->path, FILE_NOTIFY_CHANGE_DIR_NAME, false};
        bool listening = files.listen() && folders.listen();
        // Told once it listens, so nothing that comes during the first look is lost.
        folder->tell(&FolderWatch::changed);
        reached = true;
        while (listening) {
            const std::array<HANDLE, 3> events{folder->ended, files.event(), folders.event()};
            const DWORD which = WaitForMultipleObjects(3, events.data(), FALSE, INFINITE);
            if (which != WAIT_OBJECT_0 + 1 && which != WAIT_OBJECT_0 + 2) return;
            Listener& one = which == WAIT_OBJECT_0 + 1 ? files : folders;
            const auto matters = one.matters();
            if (matters.value_or(false)) folder->tell(&FolderWatch::changed);
            listening = matters.has_value() && one.listen();
        }
    } while (pause(kLookAgainMs));
}
#endif

FolderWatch::FolderWatch(QObject* parent) : QObject{parent} {}

FolderWatch::~FolderWatch() {
    for (const auto& [id, folder] : folders_) stop(*folder);
}

void FolderWatch::stop(Watched& folder) {
    const std::scoped_lock lock{folder.mutex};
    folder.owner = nullptr;
#ifdef _WIN32
    SetEvent(folder.ended);
#endif
}

void FolderWatch::watch(const std::map<std::string, std::filesystem::path>& folders) {
    std::erase_if(folders_, [&](const auto& entry) {
        const auto wanted = folders.find(entry.first);
        if (wanted != folders.end() && wanted->second == entry.second->path) return false;
        stop(*entry.second);
        return true;
    });
    for (const auto& [id, path] : folders) {
        if (folders_.contains(id)) continue;
        auto folder = std::make_shared<Watched>();
        folder->id = id;
        folder->path = path;
        folder->owner = this;
#ifdef _WIN32
        std::thread{[folder] { run(folder); }}.detach();
#endif
        folders_.emplace(id, std::move(folder));
    }
}

} // namespace atlas::app
