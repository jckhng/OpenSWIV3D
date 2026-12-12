#include "atomic_file.hpp"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif
#include <atomic>
#include <string>
#include <cerrno>
#include <stdexcept>

namespace swiv3d::detail {
namespace {
std::atomic<unsigned long long> temporary_sequence{0};
}
class AtomicFile::Impl {
public:
    explicit Impl(const std::filesystem::path& destination) {
        while (true) {
            path_ = destination;
#ifdef _WIN32
            const auto process = GetCurrentProcessId();
#else
            const auto process = getpid();
#endif
            path_ += ".tmp." + std::to_string(process) + "." + std::to_string(temporary_sequence++);
#ifdef _WIN32
            file_ = CreateFileW(path_.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL,
                                nullptr);
            if (file_ != INVALID_HANDLE_VALUE) {
                return;
            }
            if (GetLastError() == ERROR_FILE_EXISTS || GetLastError() == ERROR_ALREADY_EXISTS) {
                continue;
            }
#else
            file_ = open(path_.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
            if (file_ >= 0) {
                return;
            }
            if (errno == EEXIST) {
                continue;
            }
#endif
            throw std::runtime_error("Cannot create temporary saved file");
        }
    }

    ~Impl() {
        close_file();
        std::error_code ignored;
        std::filesystem::remove(path_, ignored);
    }

    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    void write(const std::vector<std::uint8_t>& bytes) {
        std::size_t offset = 0;
        while (offset < bytes.size()) {
#ifdef _WIN32
            DWORD written = 0;
            if (!WriteFile(file_, bytes.data() + offset, static_cast<DWORD>(bytes.size() - offset), &written,
                           nullptr) ||
                written == 0) {
                throw std::runtime_error("Cannot write saved file");
            }
#else
            const auto written = ::write(file_, bytes.data() + offset, bytes.size() - offset);
            if (written < 0 && errno == EINTR) {
                continue;
            }
            if (written <= 0) {
                throw std::runtime_error("Cannot write saved file");
            }
#endif
            offset += static_cast<std::size_t>(written);
        }
    }

    void replace(const std::filesystem::path& destination) {
#ifdef _WIN32
        if (!FlushFileBuffers(file_)) {
            throw std::runtime_error("Cannot flush saved file");
        }
        if (!close_file()) {
            throw std::runtime_error("Cannot close saved file");
        }
        constexpr unsigned replacement_attempts = 16;
        constexpr DWORD replacement_retry_ms = 5;
        DWORD error = ERROR_SUCCESS;
        for (unsigned attempt = 0; attempt < replacement_attempts; ++attempt) {
            if (MoveFileExW(path_.c_str(), destination.c_str(),
                            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                return;
            }
            error = GetLastError();
            if ((error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION) ||
                attempt + 1 == replacement_attempts) {
                break;
            }
            // Concurrent replacement can briefly deny access to the destination.
            Sleep(replacement_retry_ms);
        }
        throw std::runtime_error("Cannot replace saved file (Win32 " + std::to_string(error) + ")");
#else
        if (fsync(file_) != 0) {
            throw std::runtime_error("Cannot flush saved file");
        }
        if (!close_file()) {
            throw std::runtime_error("Cannot close saved file");
        }
        std::filesystem::rename(path_, destination);
#endif
    }

private:
    bool close_file() {
#ifdef _WIN32
        if (file_ == INVALID_HANDLE_VALUE) {
            return true;
        }
        const auto file = file_;
        file_ = INVALID_HANDLE_VALUE;
        return CloseHandle(file) != 0;
#else
        if (file_ < 0) {
            return true;
        }
        const auto file = file_;
        file_ = -1;
        return close(file) == 0;
#endif
    }

    std::filesystem::path path_;
#ifdef _WIN32
    HANDLE file_ = INVALID_HANDLE_VALUE;
#else
    int file_ = -1;
#endif
};
AtomicFile::AtomicFile(const std::filesystem::path& destination) : destination_(destination) {
    if (destination.empty()) {
        throw std::runtime_error("Save destination is empty");
    }
    if (!destination.parent_path().empty()) {
        std::filesystem::create_directories(destination.parent_path());
    }
    impl_ = std::make_unique<Impl>(destination);
}
AtomicFile::~AtomicFile() = default;
void AtomicFile::write(const std::vector<std::uint8_t>& bytes) {
    impl_->write(bytes);
}
void AtomicFile::commit() {
    impl_->replace(destination_);
}

void save_atomic_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    AtomicFile pending(path);
    pending.write(bytes);
    pending.commit();
}
void validate_atomic_destination(const std::filesystem::path& path,
                                 const std::vector<std::filesystem::path>& protected_files) {
    if (path.empty()) {
        throw std::runtime_error("Save destination is empty");
    }
    const auto destination = std::filesystem::weakly_canonical(std::filesystem::absolute(path));
    for (const auto& source : protected_files) {
        if (source.empty()) {
            continue;
        }
        const auto protected_path = std::filesystem::weakly_canonical(std::filesystem::absolute(source));
#ifdef _WIN32
        const bool same =
            CompareStringOrdinal(destination.c_str(), -1, protected_path.c_str(), -1, TRUE) == CSTR_EQUAL;
#else
        const bool same = destination == protected_path;
#endif
        if (same || (std::filesystem::exists(destination) && std::filesystem::exists(protected_path) &&
                     std::filesystem::equivalent(destination, protected_path))) {
            throw std::runtime_error("Save destination overlaps protected game data");
        }
    }
}
}
