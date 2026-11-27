#pragma once

#include <windows.h>
#include <oleidl.h>

#include <functional>
#include <string>
#include <vector>

class FileShelf {
public:
    struct Entry {
        std::wstring path;
        std::wstring name;
        std::wstring type;
        bool valid{};
        void validate();
    };

    HRESULT connect(HWND window, std::function<bool(POINTL)> overShelf,
                    std::function<bool()> expanded,
                    std::function<void(bool, bool)> update);
    void disconnect();
    void validate();
    bool addPath(std::wstring path);
    HRESULT drag(size_t index);
    void remove(size_t index);
    void clear();
    const std::vector<Entry>& entries() const { return files; }

private:
    friend class ShelfDropTarget;
    bool add(IDataObject* data);

    HWND registeredWindow{};
    std::vector<Entry> files;
};
