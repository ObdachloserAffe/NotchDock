#pragma once

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include "shelf.h"

class PhoneShare {
public:
    static constexpr int qrSize = 29;
    using Qr = std::array<bool, qrSize * qrSize>;
    static Qr encode(std::string_view url);
    PhoneShare();
    ~PhoneShare();
    static constexpr UINT receivedMessage = WM_APP + 11;
    static constexpr UINT controllerMessage = WM_APP + 42;
    static constexpr unsigned controllerMinutes = 10;
    bool start(const FileShelf& shelf, HWND owner, const std::wstring& receiveFolder,
               bool publicPermission = false, bool controller = false);
    size_t addReceived(FileShelf& shelf);
    static bool openReceiveFolder(HWND owner, const std::wstring& receiveFolder);
    void stop();
    bool active() const { return state != nullptr; }
    const Qr& code() const { return qr; }
    const std::wstring& error() const { return failure; }
    struct DisplayStatus {
        enum class Kind { Idle, Pin, Connected, Locked, Error };
        Kind kind;
        std::wstring text;
    };
    DisplayStatus displayStatus() const;
    std::wstring_view fingerprint() const;
    bool copyLink(HWND owner) const;
    static void cleanStaleKeys();
    enum class Approval { None, Remember, Connect, Strict };
    Approval approval() const;
    std::wstring peerLabel() const;
    bool asksPublicPermission() const { return askPublic; }
    bool publicBlocked() const { return blockedPublic; }
    bool strict() const;
    void decide(bool allow);
    bool connected() const;
    bool controllerMode() const { return wantsController; }
    bool controllerOnline() const;
    bool expireControllerPairing();

private:
    struct State;
    std::unique_ptr<State> state;
    std::vector<std::unique_ptr<State>> stopping;
    Qr qr{};
    std::wstring failure;
    bool askPublic{};
    bool blockedPublic{};
    bool wantsController{};
    uint64_t askedAdapter{};
    uint32_t askedAddress{};
};
