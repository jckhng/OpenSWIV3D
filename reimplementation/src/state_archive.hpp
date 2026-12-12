#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace swiv3d::detail {
class StateArchive;
template <class T>
auto checkpoint_fields(StateArchive& archive, T& value) -> decltype(value.checkpoint(archive), void()) {
    value.checkpoint(archive);
}

enum class StateMode { save, load };
constexpr std::size_t maximum_suspend_bytes = 128 * 1024 * 1024;

// Integers use little-endian 64-bit values, independent of host size_t and enum layout.
class StateArchive {
public:
    StateArchive(std::vector<std::uint8_t>& bytes, StateMode mode) : bytes_(bytes), mode_(mode) {
        if (mode == StateMode::save) {
            bytes_.clear();
        }
        require(bytes_.size() <= maximum_suspend_bytes, "Suspend data exceeds its size limit");
    }
    bool loading() const {
        return mode_ == StateMode::load;
    }
    void finish() const {
        require(!loading() || cursor_ == bytes_.size(), "Unexpected trailing suspend data");
    }
    template <class... T> void operator()(T&... values) {
        (value(values), ...);
    }
    static void require(bool condition, const char* message) {
        if (!condition) {
            throw std::runtime_error(message);
        }
    }

private:
    void raw(std::uint8_t* data, std::size_t size) {
        if (loading()) {
            require(size <= bytes_.size() - cursor_, "Truncated suspend data");
            if (size != 0) {
                std::memcpy(data, bytes_.data() + cursor_, size);
            }
            cursor_ += size;
        } else {
            require(size <= maximum_suspend_bytes - bytes_.size(), "Suspend data exceeds its size limit");
            if (size != 0) {
                bytes_.insert(bytes_.end(), data, data + size);
            }
        }
    }
    template <class T, std::enable_if_t<std::is_integral_v<T>, int> = 0> void value(T& number) {
        std::uint64_t bits = static_cast<std::uint64_t>(number);
        std::array<std::uint8_t, 8> data{};
        if (!loading()) {
            for (unsigned byte = 0; byte < data.size(); ++byte) {
                data[byte] = static_cast<std::uint8_t>(bits >> (byte * 8));
            }
        }
        raw(data.data(), data.size());
        if (!loading()) {
            return;
        }
        bits = 0;
        for (unsigned byte = 0; byte < data.size(); ++byte) {
            bits |= std::uint64_t{data[byte]} << (byte * 8);
        }
        if constexpr (std::is_signed_v<T>) {
            const auto signed_value = bits <= INT64_MAX ? static_cast<std::int64_t>(bits)
                                                        : -1 - static_cast<std::int64_t>(UINT64_MAX - bits);
            require(signed_value >= std::numeric_limits<T>::min() &&
                        signed_value <= std::numeric_limits<T>::max(),
                    "Suspend integer is out of range");
            number = static_cast<T>(signed_value);
        } else {
            require(bits <= static_cast<std::uint64_t>(std::numeric_limits<T>::max()),
                    "Suspend integer is out of range");
            number = static_cast<T>(bits);
        }
    }
    template <class T, std::enable_if_t<std::is_enum_v<T>, int> = 0> void value(T& item) {
        auto number = static_cast<std::underlying_type_t<T>>(item);
        value(number);
        if (loading()) {
            item = static_cast<T>(number);
        }
    }
    void value(float& number) {
        static_assert(sizeof(float) == sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559);
        std::uint32_t bits;
        std::memcpy(&bits, &number, sizeof(bits));
        value(bits);
        if (loading()) {
            std::memcpy(&number, &bits, sizeof(bits));
        }
        require(std::isfinite(number), "Non-finite suspend coordinate");
    }
    template <class T, std::size_t N> void value(std::array<T, N>& items) {
        if constexpr (std::is_same_v<T, std::uint8_t>) {
            raw(items.data(), items.size());
        } else {
            for (auto& item : items) {
                value(item);
            }
        }
    }
    std::size_t count(std::size_t current, std::size_t limit = 1000000) {
        auto length = static_cast<std::uint64_t>(current);
        value(length);
        require(length <= limit, "Suspend collection exceeds its size limit");
        if (loading()) {
            require(length <= bytes_.size() - cursor_, "Truncated suspend collection");
        }
        return static_cast<std::size_t>(length);
    }
    void value(std::string& text) {
        const auto size = count(text.size());
        if (loading()) {
            text.resize(size);
        }
        raw(reinterpret_cast<std::uint8_t*>(text.data()), size);
    }
    template <class T> void value(std::vector<T>& items) {
        constexpr auto limit = maximum_suspend_bytes / sizeof(T);
        const auto size = count(items.size(), limit);
        if (loading()) {
            items.resize(size);
        }
        if constexpr (std::is_same_v<T, std::uint8_t>) {
            raw(items.data(), items.size());
        } else {
            for (auto& item : items) {
                value(item);
            }
        }
    }
    template <class T> void value(std::deque<T>& items) {
        const auto size = count(items.size());
        if (loading()) {
            items.resize(size);
        }
        for (auto& item : items) {
            value(item);
        }
    }
    template <class T> void value(std::optional<T>& item) {
        bool present = item.has_value();
        value(present);
        if (loading()) {
            if (present) {
                item.emplace();
            } else {
                item.reset();
            }
        }
        if (present) {
            value(*item);
        }
    }
    template <class T> void value(std::unique_ptr<T>& item) {
        bool present = static_cast<bool>(item);
        value(present);
        if (loading()) {
            item = present ? std::make_unique<T>() : nullptr;
        }
        if (present) {
            value(*item);
        }
    }
    template <class K, class V> void value(std::map<K, V>& items) {
        const auto size = count(items.size());
        if (loading()) {
            items.clear();
            for (std::size_t index = 0; index < size; ++index) {
                K key{};
                V item{};
                (*this)(key, item);
                require(items.emplace(key, std::move(item)).second, "Duplicate suspend map key");
            }
            return;
        }
        for (auto& entry : items) {
            auto key = entry.first;
            (*this)(key, entry.second);
        }
    }
    template <class T, std::enable_if_t<std::is_class_v<T>, int> = 0> void value(T& item) {
        checkpoint_fields(*this, item);
    }

    std::vector<std::uint8_t>& bytes_;
    StateMode mode_;
    std::size_t cursor_ = 0;
};
}
