#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shobjidl.h>

#include "native_campaign.hpp"
#include "setup_ids.h"

#include <memory>
#include <stdexcept>

namespace swiv3d::host {
namespace {
struct Setup {
    std::filesystem::path destination;
    Installation game, other;
    std::optional<unsigned> language;
    MenuText text;
};

void translate(HWND dialog, Setup& setup) {
    const auto& text = setup.text;
    setup.text.select(setup.language.value_or(0));
    const auto label = [&](int id, const char* key) { SetDlgItemTextW(dialog, id, text.wide(key).c_str()); };
    SetWindowTextW(dialog, (L"OpenSWIV3D - " + text.wide("Game folders")).c_str());
    label(ID_LANGUAGE_LABEL, "Game language");
    label(ID_INTRO, "Choose the game or disc folder. The edition is detected automatically.");
    label(ID_HINT, "Clear a path to remove it. Original files stay untouched.");
    label(ID_MAIN_TITLE, "Main game");
    label(ID_SECOND_TITLE, "Second edition (optional)");
    label(ID_FOLDER_LABEL, "Folder");
    label(ID_OTHER_LABEL, "Folder");
    label(ID_CUE_LABEL, "CD cue (optional)");
    label(ID_SECOND_CUE_LABEL, "CD cue (optional)");
    for (int button = ID_BROWSE; button <= ID_BROWSE_OTHER_MUSIC; ++button) { label(button, "Browse..."); }
    label(IDOK, "Check and play");
    label(IDCANCEL, "Cancel");

    const auto combo = GetDlgItem(dialog, ID_LANGUAGE);
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    const auto add = [&](const std::wstring& value) {
        SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(value.c_str()));
    };
    add(text.wide("Pilot default"));
    for (unsigned i = 0; i < menu_language_count; ++i) {
        MenuText language;
        language.select(i);
        add(language.wide("English"));
    }
    SendMessageW(combo, CB_SETCURSEL, setup.language ? *setup.language + 1 : 0, 0);
}

void browse(HWND dialog, int field, const MenuText& text) {
    IFileOpenDialog* raw = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&raw)))) {
        throw std::runtime_error("Cannot open picker. Enter the path in the field instead.");
    }
    const auto release = [](IUnknown* item) { item->Release(); };
    std::unique_ptr<IFileOpenDialog, decltype(release)> picker(raw, release);
    const bool folder = field == ID_GAME || field == ID_OTHER;
    picker->SetOptions(FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR |
                       (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
    const auto description = text.wide("CD cue sheets");
    const COMDLG_FILTERSPEC cue{description.c_str(), L"*.cue"};
    if (!folder) { picker->SetFileTypes(1, &cue); }
    if (FAILED(picker->Show(dialog))) { return; }
    IShellItem* item = nullptr;
    if (FAILED(picker->GetResult(&item))) { return; }
    std::unique_ptr<IShellItem, decltype(release)> selected(item, release);
    PWSTR path = nullptr;
    if (SUCCEEDED(selected->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        SetDlgItemTextW(dialog, field, path);
        CoTaskMemFree(path);
    }
}

std::filesystem::path read_field(HWND dialog, int field) {
    const int length = GetWindowTextLengthW(GetDlgItem(dialog, field));
    std::wstring text(length + 1, 0);
    text.resize(GetDlgItemTextW(dialog, field, text.data(), length + 1));
    if (text.size() >= 2 && text.front() == L'"' && text.back() == L'"') { text = text.substr(1, text.size() - 2); }
    return text;
}

INT_PTR CALLBACK setup_proc(HWND dialog, UINT message, WPARAM word, LPARAM data) {
    if (message == WM_INITDIALOG) {
        SetWindowLongPtrW(dialog, DWLP_USER, data);
        auto& initial = *reinterpret_cast<Setup*>(data);
        try {
            translate(dialog, initial);
        } catch (const std::exception&) {
            EndDialog(dialog, -1);
            return TRUE;
        }
        SetDlgItemTextW(dialog, ID_GAME, initial.game.game.c_str());
        SetDlgItemTextW(dialog, ID_MUSIC, initial.game.cue.c_str());
        SetDlgItemTextW(dialog, ID_OTHER, initial.other.game.c_str());
        SetDlgItemTextW(dialog, ID_OTHER_MUSIC, initial.other.cue.c_str());
        return TRUE;
    }
    if (message != WM_COMMAND) { return FALSE; }
    const int command = LOWORD(word);
    auto& setup = *reinterpret_cast<Setup*>(GetWindowLongPtrW(dialog, DWLP_USER));
    try {
        if (command == ID_LANGUAGE && HIWORD(word) == CBN_SELCHANGE) {
            const auto index = SendDlgItemMessageW(dialog, ID_LANGUAGE, CB_GETCURSEL, 0, 0);
            if (index < 0 || index > menu_language_count) { return FALSE; }
            setup.language.reset();
            if (index) { setup.language = static_cast<unsigned>(index - 1); }
            translate(dialog, setup);
        } else if (command >= ID_BROWSE && command <= ID_BROWSE_OTHER_MUSIC) {
            browse(dialog, ID_GAME + command - ID_BROWSE, setup.text);
        } else if (command == IDCANCEL) {
            EndDialog(dialog, IDCANCEL);
        } else if (command == IDOK) {
            Installation game{read_field(dialog, ID_GAME), read_field(dialog, ID_MUSIC)};
            Installation other{read_field(dialog, ID_OTHER), read_field(dialog, ID_OTHER_MUSIC)};
            validate_installations(game, other);
            save_installation(setup.destination, game, other);
            setup.game = std::move(game);
            setup.other = std::move(other);
            EndDialog(dialog, IDOK);
        } else { return FALSE; }
    } catch (const std::exception& error) {
        const auto& text = setup.text;
        auto message = text.wide(error.what());
        if (!text.contains(error.what())) {
            message = text.wide("Check the game data and CD music files") + L"\n\n" + message;
        }
        MessageBoxW(dialog, message.c_str(), text.wide("Check game folders").c_str(), MB_OK | MB_ICONWARNING);
    }
    return TRUE;
}
}

bool configure_games(const std::filesystem::path& path, Installation& game, Installation& other,
                     const std::filesystem::path& settings, const std::filesystem::path& profile) {
    Setup setup{path, game, other};
    auto initial = settings;
    if (!game.game.empty()) {
        try {
            initial = campaign_source(game, settings, profile).settings;
        } catch (const std::exception&) {
            // Still allow the player to repair a moved or incomplete installation.
        }
    }
    setup.language = load_native_options(initial).game_language;
    const auto previous = setup.language;
    const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const auto result = DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(ID_SETUP),
                                        nullptr, setup_proc, reinterpret_cast<LPARAM>(&setup));
    if (SUCCEEDED(com)) { CoUninitialize(); }
    if (result == -1) { throw std::runtime_error("Cannot open game setup"); }
    if (result != IDOK) { return false; }
    if (previous != setup.language) {
        const auto destination = campaign_source(setup.game, settings, profile).settings;
        auto options = load_native_options(destination);
        options.game_language = setup.language;
        save_native_options(destination, options);
    }
    game = std::move(setup.game);
    other = std::move(setup.other);
    return true;
}
}
