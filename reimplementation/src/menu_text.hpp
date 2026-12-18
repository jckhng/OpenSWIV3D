#pragma once
#include "swiv3d/assets.hpp"
#include <map>
#include <set>
#include <string>

namespace swiv3d::host {

inline constexpr unsigned menu_language_count = 8;

// The original fonts use DOS bytes. Platform dialogs need Unicode.
class MenuText {
public:
    void select(unsigned language, const Archive* globals = nullptr);
    std::string label(const std::string& key) const;
    std::wstring wide(const std::string& key) const;
    unsigned glyph(unsigned char code) const;
    bool contains(const std::string& key) const { return labels_.count(key) != 0; }
    bool uses_original(const std::string& key) const { return original_.count(key) != 0; }

private:
    unsigned page_ = 0;
    std::map<std::string, std::string> labels_;
    std::set<std::string> original_;
};
}
