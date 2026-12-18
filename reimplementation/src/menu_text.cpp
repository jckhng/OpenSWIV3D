#include "menu_text.hpp"
#include "menu_catalog.hpp"
#include "combat_math.hpp"

#include <algorithm>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace swiv3d::host {
namespace {
constexpr std::wstring_view western =
    L"ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜø£Ø×ƒ"
    L"áíóúñÑªº¿®¬½¼¡«»░▒▓│┤ÁÂÀ©╣║╗╝¢¥┐"
    L"└┴┬├─┼ãÃ╚╔╩╦╠═╬¤ðÐÊËÈıÍÎÏ┘┌█▄¦Ì▀"
    L"ÓßÔÒõÕµþÞÚÛÙýÝ¯´­±‗¾¶§÷¸°¨·¹³²■ ";
constexpr std::wstring_view central =
    L"ÇüéâäůćçłëŐőîŹÄĆÉĹĺôöĽľŚśÖÜŤťŁ×č"
    L"áíóúĄąŽžĘę¬źČş«»░▒▓│┤ÁÂĚŞ╣║╗╝Żż┐"
    L"└┴┬├─┼Ăă╚╔╩╦╠═╬¤đĐĎËďŇÍÎě┘┌█▄ŢŮ▀"
    L"ÓßÔŃńňŠšŔÚŕŰýÝţ´­˝˛ˇ˘§÷¸°¨˙űŘř■ ";

using Dictionary = std::map<std::string, std::string>;

std::string encode(const std::wstring& value, unsigned page) {
    const auto charset = page ? central : western;
    std::string bytes;
    for (auto letter : value) {
        if (letter < 128) {
            bytes += static_cast<char>(letter);
            continue;
        }
        const auto index = charset.find(letter);
        if (index == charset.npos) { throw std::runtime_error("Unsupported menu character"); }
        bytes += static_cast<char>(128 + index);
    }
    return bytes;
}

Dictionary catalog(unsigned language, unsigned page) {
    Dictionary labels;
    for (std::wstring line : menu_catalog) {
        if (line.empty()) { continue; }
        if (line.back() == L'\r') { line.pop_back(); }
        std::wistringstream row(line);
        std::wstring cell;
        std::string key;
        for (unsigned column = 0; column < menu_language_count; ++column) {
            if (!std::getline(row, cell, L'\t') || cell.empty()) {
                throw std::runtime_error("Missing menu translation for " + key);
            }
            if (column == 0) { key = encode(cell, 0); }
            if (column == language && !labels.emplace(key, encode(cell, page)).second) {
                throw std::runtime_error("Duplicate menu translation for " + key);
            }
        }
        if (!row.eof()) { throw std::runtime_error("Extra menu translation for " + key); }
    }
    return labels;
}

std::string game_label(const std::vector<std::uint8_t>& strings, unsigned group, unsigned id) {
    const auto lookup = [&](std::size_t offset, unsigned key) {
        for (; offset + 8 <= strings.size(); offset += 8) {
            const auto candidate = static_cast<unsigned>(detail::combat_math::word(strings, offset));
            if (candidate == UINT32_MAX) { break; }
            if (candidate == key) {
                return static_cast<std::size_t>(detail::combat_math::word(strings, offset + 4));
            }
        }
        return strings.size();
    };
    const auto start = lookup(lookup(0, group), id);
    if (start >= strings.size()) { return {}; }
    const auto begin = strings.begin() + start;
    const auto end = std::find(begin, strings.end(), 0);
    if (end == strings.end()) { return {}; }
    return {begin, end};
}
}

void MenuText::select(unsigned language, const Archive* globals) {
    language = language < menu_language_count ? language : 0;
    const unsigned page = language == 5 || language == 6 ? 1 : 0;
    auto labels = catalog(language, page);
    original_.clear();
    if (globals) {
        const auto strings = globals->load(100);
        const auto pages = game_label(strings, 0x630002, 0);
        struct Entry { const char* key; unsigned group, id; };
        constexpr Entry shared[]{
            {"Main menu", 1, 0}, {"Continue", 1, 11}, {"Restart mission", 1, 12},
            {"Quit game", 1, 19}, {"Delete pilot", 0, 11},
            {"On", 0, 100}, {"Off", 0, 101}
        };
        if (language < pages.size() && pages[language] == '0' + page) {
            for (const auto& entry : shared) {
                auto label = game_label(strings, (language << 16) + entry.group, entry.id);
                if (label.empty() || label.front() == '#' || label.find('%') != label.npos) { continue; }
                std::replace(label.begin(), label.end(), '|', ' ');
                labels[entry.key] = label;
                original_.insert(entry.key);
            }
        }
    }
    labels_ = std::move(labels);
    page_ = page;
}

std::string MenuText::label(const std::string& key) const {
    const auto found = labels_.find(key);
    return found == labels_.end() ? key : found->second;
}

std::wstring MenuText::wide(const std::string& key) const {
    const auto charset = page_ ? central : western;
    std::wstring result;
    for (unsigned char byte : label(key)) {
        result += byte < 128 ? static_cast<wchar_t>(byte) : charset[byte - 128];
    }
    return result;
}

unsigned MenuText::glyph(unsigned char code) const {
    if (code == 127) { return 0; }
    return code < 128 ? code : code + 128 * page_;
}
}
