#include "launcher.h"

#include <shellapi.h>
#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwchar>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using Microsoft::WRL::ComPtr;
constexpr wchar_t storage[] = L"Software\\IslandOverlay\\Launcher";

std::wstring slotKey(size_t index) { return L"Slot" + std::to_wstring(index); }

std::wstring shellTarget(const std::wstring& target) {
    if (target.find(L'!') != std::wstring::npos &&
        target.find_first_of(L"\\/:") == std::wstring::npos) {
        return L"shell:AppsFolder\\" + target;
    }
    return target;
}

std::wstring nameOf(IShellItem* item, SIGDN kind) {
    PWSTR raw{};
    if (FAILED(item->GetDisplayName(kind, &raw)) || !raw) return {};
    std::wstring name(raw);
    CoTaskMemFree(raw);
    return name;
}

std::array<Launcher::Shortcut, 2> presets() {
    std::array<Launcher::Shortcut, 2> found;
    ComPtr<IShellItem> apps;
    ComPtr<IEnumShellItems> list;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr,
            IID_PPV_ARGS(apps.GetAddressOf()))) ||
        FAILED(apps->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(list.GetAddressOf())))) {
        return found;
    }
    ComPtr<IShellItem> item;
    while (list->Next(1, item.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
        auto name = nameOf(item.Get(), SIGDN_NORMALDISPLAY);
        const size_t index = _wcsicmp(name.c_str(), L"Spotify") == 0 ? 0 :
            _wcsicmp(name.c_str(), L"Minecraft Launcher") == 0 ? 1 : found.size();
        if (index == found.size() || !found[index].target.empty()) continue;
        auto path = nameOf(item.Get(), SIGDN_DESKTOPABSOLUTEPARSING);
        if (!path.empty()) found[index] = {std::move(name), std::move(path)};
        if (!found[0].target.empty() && !found[1].target.empty()) break;
    }
    return found;
}

Launcher::Shortcut pickFile(HWND owner) {
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(dialog.GetAddressOf())))) return {};
    const COMDLG_FILTERSPEC filters[]{{L"Programme und Verkn\u00FCpfungen", L"*.exe;*.lnk;*.url"}};
    dialog->SetFileTypes(ARRAYSIZE(filters), filters);
    dialog->SetOptions(FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_NODEREFERENCELINKS |
                       FOS_NOCHANGEDIR | FOS_DONTADDTORECENT);
    dialog->SetTitle(L"Verkn\u00FCpfung hinzuf\u00FCgen");
    ComPtr<IShellItem> item;
    if (FAILED(dialog->Show(owner)) || FAILED(dialog->GetResult(item.GetAddressOf()))) return {};
    auto path = nameOf(item.Get(), SIGDN_FILESYSPATH);
    const auto dot = path.rfind(L'.');
    if (dot == std::wstring::npos) return {};
    const auto extension = path.c_str() + dot;
    if (_wcsicmp(extension, L".exe") && _wcsicmp(extension, L".lnk") &&
        _wcsicmp(extension, L".url")) return {};
    const auto base = path.find_last_of(L"\\/") + 1;
    return {path.substr(base, dot - base), std::move(path)};
}
}

void Launcher::load() {
    for (size_t i = 0; i < slots.size(); ++i) {
        DWORD bytes{};
        const auto key = slotKey(i);
        if (RegGetValueW(HKEY_CURRENT_USER, storage, key.c_str(), RRF_RT_REG_MULTI_SZ, nullptr,
                         nullptr, &bytes) != ERROR_SUCCESS || !bytes || bytes > 128 * 1024) continue;
        std::vector<wchar_t> data(bytes / sizeof(wchar_t) + 2, L'\0');
        if (RegGetValueW(HKEY_CURRENT_USER, storage, key.c_str(), RRF_RT_REG_MULTI_SZ, nullptr,
                         data.data(), &bytes) != ERROR_SUCCESS) continue;
        std::wstring name = data.data();
        if (name.empty() || name.size() + 1 >= data.size()) continue;
        std::wstring target = data.data() + name.size() + 1;
        if (!target.empty()) slots[i] = {std::move(name), std::move(target)};
    }
}

void Launcher::save(size_t index) {
    HKEY key{};
    if (RegCreateKeyExW(HKEY_CURRENT_USER, storage, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS) return;
    const auto name = slotKey(index);
    const auto& slot = slots[index];
    if (slot.target.empty()) {
        RegDeleteValueW(key, name.c_str());
    } else {
        auto data = slot.name + L'\0' + slot.target + L'\0';
        RegSetValueExW(key, name.c_str(), 0, REG_MULTI_SZ,
            reinterpret_cast<const BYTE*>(data.c_str()),
            static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
    }
    RegCloseKey(key);
}

void Launcher::edit(HWND owner, size_t index) {
    if (index >= slots.size()) return;
    const auto apps = presets();
    const auto popup = CreatePopupMenu();
    if (!popup) return;
    AppendMenuW(popup, MF_STRING | (apps[0].target.empty() ? MF_GRAYED : 0), 1, L"Spotify");
    AppendMenuW(popup, MF_STRING | (apps[1].target.empty() ? MF_GRAYED : 0), 2, L"Minecraft Launcher");
    AppendMenuW(popup, MF_STRING, 3, L"Programm oder Verkn\u00FCpfung ausw\u00E4hlen\u2026");
    if (!slots[index].target.empty()) {
        AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(popup, MF_STRING, 4, L"Verkn\u00FCpfung entfernen");
    }
    POINT cursor{};
    GetCursorPos(&cursor);
    SetForegroundWindow(owner);
    const auto selected = TrackPopupMenuEx(popup, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                           cursor.x, cursor.y, owner, nullptr);
    DestroyMenu(popup);
    PostMessageW(owner, WM_NULL, 0, 0);
    if (selected == 4) {
        slots[index] = {};
    } else {
        auto shortcut = selected == 3 ? pickFile(owner) :
            selected >= 1 && selected <= apps.size() ? apps[selected - 1] : Shortcut{};
        if (shortcut.target.empty()) return;
        slots[index] = std::move(shortcut);
    }
    save(index);
}

bool Launcher::launch(HWND owner, size_t index) const {
    if (index >= slots.size() || slots[index].target.empty()) return false;
    return launchTarget(owner, slots[index].target);
}

std::vector<Launcher::Shortcut> Launcher::installedApps() {
    std::vector<Shortcut> entries;
    ComPtr<IShellItem> apps;
    ComPtr<IEnumShellItems> list;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr,
            IID_PPV_ARGS(apps.GetAddressOf()))) ||
        FAILED(apps->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(list.GetAddressOf())))) return entries;
    ComPtr<IShellItem> item;
    while (list->Next(1, item.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
        auto name = nameOf(item.Get(), SIGDN_NORMALDISPLAY);
        auto target = nameOf(item.Get(), SIGDN_DESKTOPABSOLUTEPARSING);
        if (!name.empty() && !target.empty()) entries.push_back({std::move(name), std::move(target)});
    }
    std::ranges::sort(entries, [](const auto& left, const auto& right) {
        return _wcsicmp(left.name.c_str(), right.name.c_str()) < 0;
    });
    return entries;
}

bool Launcher::launchTarget(HWND owner, const std::wstring& target) {
    if (target.empty()) return false;
    const auto path = shellTarget(target);
    PIDLIST_ABSOLUTE item{};
    if (SUCCEEDED(SHParseDisplayName(path.c_str(), nullptr, &item, 0, nullptr))) {
        SHELLEXECUTEINFOW execute{sizeof(execute)};
        execute.fMask = SEE_MASK_IDLIST;
        execute.hwnd = owner;
        execute.lpIDList = item;
        execute.nShow = SW_SHOWNORMAL;
        const bool started = ShellExecuteExW(&execute) != FALSE;
        CoTaskMemFree(item);
        return started;
    }
    return reinterpret_cast<INT_PTR>(ShellExecuteW(owner, L"open", path.c_str(),
        nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

bool Launcher::icon(const std::wstring& target, int size, IWICImagingFactory* factory,
                    IWICBitmap** bitmap) {
    const auto path = shellTarget(target);
    ComPtr<IShellItemImageFactory> image;
    if (SUCCEEDED(SHCreateItemFromParsingName(path.c_str(), nullptr,
            IID_PPV_ARGS(image.GetAddressOf())))) {
        HBITMAP picture{};
        if (SUCCEEDED(image->GetImage({size, size}, SIIGBF_ICONONLY | SIIGBF_INCACHEONLY, &picture))) {
            const HRESULT result = factory->CreateBitmapFromHBITMAP(picture, nullptr,
                WICBitmapUsePremultipliedAlpha, bitmap);
            DeleteObject(picture);
            if (SUCCEEDED(result)) return true;
        }
    }
    const auto icon = shellIcon(target);
    if (!icon) return false;
    const auto result = factory->CreateBitmapFromHICON(icon, bitmap);
    DestroyIcon(icon);
    return SUCCEEDED(result);
}

HICON Launcher::shellIcon(const std::wstring& target) {
    const auto path = shellTarget(target);
    PIDLIST_ABSOLUTE item{};
    if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &item, 0, nullptr))) return nullptr;
    SHFILEINFOW info{};
    SHGetFileInfoW(reinterpret_cast<PCWSTR>(item), 0, &info, sizeof(info),
                   SHGFI_PIDL | SHGFI_ICON | SHGFI_LARGEICON);
    CoTaskMemFree(item);
    return info.hIcon;
}

bool Launcher::capture(Capture action) {
    INPUT input[6]{};
    UINT keyCount{};
    const auto key = [&](WORD value, DWORD flags) {
        input[keyCount].type = INPUT_KEYBOARD;
        input[keyCount].ki.wVk = value;
        input[keyCount].ki.dwFlags = flags;
        ++keyCount;
    };
    const bool shift = action != Capture::Screenshot;
    const WORD letter = action == Capture::Screenshot ? VK_SNAPSHOT : 'S';
    const DWORD extended = action == Capture::Screenshot ? KEYEVENTF_EXTENDEDKEY : 0;
    key(VK_LWIN, 0);
    if (shift) key(VK_LSHIFT, 0);
    key(letter, extended);
    key(letter, extended | KEYEVENTF_KEYUP);
    if (shift) key(VK_LSHIFT, KEYEVENTF_KEYUP);
    key(VK_LWIN, KEYEVENTF_KEYUP);
    return SendInput(keyCount, input, sizeof(INPUT)) == keyCount;
}
