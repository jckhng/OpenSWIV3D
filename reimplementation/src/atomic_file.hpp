#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>
namespace swiv3d::detail {
class AtomicFile {
public:
    explicit AtomicFile(const std::filesystem::path& destination);
    ~AtomicFile();
    void write(const std::vector<std::uint8_t>& bytes);
    void commit();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
    std::filesystem::path destination_;
};
void save_atomic_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes);
void validate_atomic_destination(const std::filesystem::path& path,
                                 const std::vector<std::filesystem::path>& protected_files);
}
