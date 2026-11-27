#include "shelf.h"

#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <utility>

namespace {
using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;

FORMATETC fileFormat() { return {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; }

class ShelfDragSource final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IDropSource> {
public:
    IFACEMETHODIMP QueryContinueDrag(BOOL escape, DWORD keys) override {
        if (escape) return DRAGDROP_S_CANCEL;
        return keys & MK_LBUTTON ? S_OK : DRAGDROP_S_DROP;
    }

    IFACEMETHODIMP GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
};
}

class ShelfDropTarget final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IDropTarget> {
public:
    ShelfDropTarget(FileShelf& owner, std::function<bool(POINTL)> overShelf,
                    std::function<bool()> expanded,
                    std::function<void(bool, bool)> update)
        : shelf(owner), hit(std::move(overShelf)), expanded(std::move(expanded)),
          changed(std::move(update)) {}

    IFACEMETHODIMP DragEnter(IDataObject* data, DWORD, POINTL point, DWORD* effect) override {
        auto format = fileFormat();
        hasFiles = data && data->QueryGetData(&format) == S_OK;
        *effect = offer(point, *effect);
        return S_OK;
    }

    IFACEMETHODIMP DragOver(DWORD, POINTL point, DWORD* effect) override {
        *effect = offer(point, *effect);
        return S_OK;
    }

    IFACEMETHODIMP DragLeave() override {
        hasFiles = false;
        changed(false, false);
        return S_OK;
    }

    IFACEMETHODIMP Drop(IDataObject* data, DWORD, POINTL point, DWORD* effect) override {
        const auto permitted = offer(point, *effect);
        *effect = DROPEFFECT_NONE;
        hasFiles = false;
        try {
            if (permitted && data && shelf.add(data)) *effect = permitted;
        } catch (...) {
            changed(false, false);
            return E_OUTOFMEMORY;
        }
        changed(false, *effect != DROPEFFECT_NONE);
        return S_OK;
    }

private:
    DWORD offer(POINTL point, DWORD effects) {
        // Shelf entries are references. Never advertise a move.
        const DWORD permitted = effects & DROPEFFECT_LINK ? DROPEFFECT_LINK : effects & DROPEFFECT_COPY;
        const bool over = hasFiles && permitted != DROPEFFECT_NONE && hit(point);
        changed(over, false);
        return over && expanded() ? permitted : DROPEFFECT_NONE;
    }

    FileShelf& shelf;
    std::function<bool(POINTL)> hit;
    std::function<bool()> expanded;
    std::function<void(bool, bool)> changed;
    bool hasFiles{};
};

HRESULT FileShelf::connect(HWND window, std::function<bool(POINTL)> overShelf,
                           std::function<bool()> expanded,
                           std::function<void(bool, bool)> update) {
    const auto target = Make<ShelfDropTarget>(*this, std::move(overShelf), std::move(expanded),
                                              std::move(update));
    if (!target) return E_OUTOFMEMORY;
    const auto result = RegisterDragDrop(window, target.Get());
    if (SUCCEEDED(result)) registeredWindow = window;
    return result;
}

void FileShelf::disconnect() {
    if (registeredWindow) RevokeDragDrop(std::exchange(registeredWindow, nullptr));
}

void FileShelf::Entry::validate() {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    valid = attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool FileShelf::add(IDataObject* data) {
    auto format = fileFormat();
    struct Medium {
        STGMEDIUM value{};
        ~Medium() { if (value.tymed != TYMED_NULL) ReleaseStgMedium(&value); }
    } medium;
    if (FAILED(data->GetData(&format, &medium.value)) || medium.value.tymed != TYMED_HGLOBAL ||
        !medium.value.hGlobal) return false;
    const auto drop = reinterpret_cast<HDROP>(medium.value.hGlobal);
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    bool accepted = false;
    for (UINT index = 0; index < count; ++index) {
        const UINT length = DragQueryFileW(drop, index, nullptr, 0);
        if (!length) continue;
        std::wstring path(static_cast<size_t>(length) + 1, L'\0');
        if (DragQueryFileW(drop, index, path.data(), length + 1) != length) continue;
        path.resize(length);
        accepted = addPath(std::move(path)) || accepted;
    }
    return accepted;
}

bool FileShelf::addPath(std::wstring path) {
    const auto nameStart = path.find_last_of(L"\\/") + 1;
    Entry entry{std::move(path), {}, {}, false};
    entry.name = entry.path.substr(nameStart);
    entry.validate();
    if (!entry.valid) return false;
    const auto extension = entry.name.rfind(L'.');
    entry.type = extension != std::wstring::npos && extension > 0 &&
        extension + 1 < entry.name.size() ? entry.name.substr(extension + 1) : L"Datei";
    const auto existing = std::ranges::find(files, entry.path, &Entry::path);
    if (existing == files.end()) files.push_back(std::move(entry));
    else existing->valid = true;
    return true;
}

void FileShelf::validate() {
    for (auto& entry : files) entry.validate();
}

HRESULT FileShelf::drag(size_t index) {
    auto& entry = files[index];
    entry.validate();
    if (!entry.valid) return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    ComPtr<IShellItem> item;
    auto result = SHCreateItemFromParsingName(entry.path.c_str(), nullptr,
        IID_PPV_ARGS(item.GetAddressOf()));
    if (FAILED(result)) return result;
    ComPtr<IDataObject> data;
    result = item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(data.GetAddressOf()));
    if (FAILED(result)) return result;
    auto format = fileFormat();
    if (data->QueryGetData(&format) != S_OK) return DV_E_FORMATETC;
    const auto source = Make<ShelfDragSource>();
    if (!source) return E_OUTOFMEMORY;
    DWORD effect{};
    return DoDragDrop(data.Get(), source.Get(), DROPEFFECT_COPY | DROPEFFECT_LINK, &effect);
}

void FileShelf::remove(size_t index) {
    files.erase(files.begin() + static_cast<std::ptrdiff_t>(index));
}

void FileShelf::clear() { files.clear(); }
