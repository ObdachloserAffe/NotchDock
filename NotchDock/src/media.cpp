#include "media.h"
#include "diagnostics.h"
#include <winrt/Windows.Foundation.Collections.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <mutex>
#include <utility>

namespace {
using namespace winrt;
using namespace Windows::Media::Control;
using namespace Windows::Graphics::Imaging;
using namespace Windows::Storage::Streams;
using Manager = GlobalSystemMediaTransportControlsSessionManager;
using Session = GlobalSystemMediaTransportControlsSession;
using Status = GlobalSystemMediaTransportControlsSessionPlaybackStatus;
constexpr std::chrono::milliseconds coverRetryDelays[]{std::chrono::milliseconds{400},
    std::chrono::milliseconds{900}, std::chrono::milliseconds{1800}};

void mediaError(std::uint32_t code = E_FAIL) {
    diagnostics::log(diagnostics::Event::MediaOperation, diagnostics::Domain::HResult, code);
}
}

struct Media::State {
    using Task = std::function<void(State&)>;

    struct Inbox {
        std::mutex mutex;
        HWND window{};
        UINT message{};
        std::vector<Task> tasks;

        void post(Task task) {
            const std::lock_guard lock(mutex);
            if (!window) return;
            if (!tasks.empty() || PostMessageW(window, message, 0, 0)) {
                tasks.push_back(std::move(task));
            }
        }

        void close() {
            const std::lock_guard lock(mutex);
            window = nullptr;
            tasks.clear();
        }
    };

    std::shared_ptr<Inbox> inbox = std::make_shared<Inbox>();
    Manager manager{nullptr};
    Session session{nullptr};
    Manager::CurrentSessionChanged_revoker currentChanged;
    Session::MediaPropertiesChanged_revoker propertiesChanged;
    Session::PlaybackInfoChanged_revoker playbackChanged;
    Session::TimelinePropertiesChanged_revoker timelineChanged;
    IRandomAccessStreamReference thumbnail{nullptr};
    std::shared_ptr<const Cover> artwork;
    std::wstring title;
    std::wstring artist;
    std::wstring album;
    uint64_t sessionId{};
    uint64_t trackId{};
    uint64_t propertiesId{};
    uint64_t coverId{};
    size_t thumbnailAttempt{};
    bool requestedCover{};
    bool requestingTrack{};
    bool expanded{};
    bool active{};
    bool isPlaying{};
    bool previous{};
    bool toggle{};
    bool next{};
    bool seek{};
    int64_t start{};
    int64_t end{};
    int64_t minSeek{};
    int64_t maxSeek{};
    double position{};
    double rate{};
    winrt::clock::time_point updated{};

    static fire_and_forget requestManager(std::shared_ptr<Inbox> target) {
        try {
            co_await resume_background();
            auto result = co_await Manager::RequestAsync();
            target->post([result](State& self) {
                self.manager = result;
                self.currentChanged = result.CurrentSessionChanged(auto_revoke,
                    [target = self.inbox](auto&&, auto&&) {
                        target->post([](State& state) { state.selectSession(); });
                    });
                self.selectSession();
            });
        } catch (const hresult_error& error) { mediaError(error.code()); }
        catch (...) { mediaError(); }
    }

    void selectSession() {
        auto current = manager.GetCurrentSession();
        if (current == session) return;
        propertiesChanged.revoke();
        playbackChanged.revoke();
        timelineChanged.revoke();
        session = current;
        const auto id = ++sessionId;
        ++trackId;
        ++propertiesId;
        requestingTrack = false;
        clearTrack();
        start = end = 0;
        active = isPlaying = previous = toggle = next = seek = false;
        if (!session) return;

        propertiesChanged = session.MediaPropertiesChanged(auto_revoke,
            [target = inbox, id](auto&&, auto&&) {
                target->post([id](State& self) {
                    if (id == self.sessionId) self.refreshTrack();
                });
            });
        const auto onPlayback = [target = inbox, id](auto&&, auto&&) {
            target->post([id](State& self) {
                if (id == self.sessionId) self.refreshPlayback();
            });
        };
        playbackChanged = session.PlaybackInfoChanged(auto_revoke, onPlayback);
        timelineChanged = session.TimelinePropertiesChanged(auto_revoke, onPlayback);
        refreshTrack();
        refreshPlayback();
    }

    void refreshPlayback() {
        const auto info = session.GetPlaybackInfo();
        const auto timeline = session.GetTimelineProperties();
        const auto status = info ? info.PlaybackStatus() : Status::Closed;
        isPlaying = status == Status::Playing;
        active = isPlaying || status == Status::Paused || status == Status::Changing;
        const auto controls = info ? info.Controls() : nullptr;
        previous = controls && controls.IsPreviousEnabled();
        next = controls && controls.IsNextEnabled();
        toggle = controls && (controls.IsPlayPauseToggleEnabled() ||
            (isPlaying ? controls.IsPauseEnabled() : controls.IsPlayEnabled()));
        rate = 1.0;
        if (info) {
            if (const auto playbackRate = info.PlaybackRate()) rate = playbackRate.Value();
        }
        if (!std::isfinite(rate)) rate = 1.0;
        start = timeline ? timeline.StartTime().count() : 0;
        end = timeline ? timeline.EndTime().count() : 0;
        minSeek = timeline ? std::max(start, timeline.MinSeekTime().count()) : 0;
        maxSeek = timeline ? std::min(end, timeline.MaxSeekTime().count()) : 0;
        seek = controls && controls.IsPlaybackPositionEnabled() && maxSeek > minSeek;
        position = timeline ? static_cast<double>(timeline.Position().count()) : 0.0;
        updated = timeline ? timeline.LastUpdatedTime() : winrt::clock::now();
        if (updated.time_since_epoch().count() <= 0) updated = winrt::clock::now();
        syncCover();
    }

    void clearTrack() {
        title.clear();
        artist.clear();
        album.clear();
        thumbnail = nullptr;
        artwork.reset();
        requestedCover = false;
        ++coverId;
    }

    void refreshTrack() {
        if (!session) return;
        requestTrack(inbox, session, ++propertiesId);
        requestingTrack = true;
    }

    static fire_and_forget requestTrack(std::shared_ptr<Inbox> target, Session source,
                                        uint64_t id, size_t attempt = 0) {
        std::wstring title, artist, album;
        IRandomAccessStreamReference image{nullptr};
        bool hasProperties = false;
        try {
            co_await resume_background();
            if (attempt) co_await resume_after(coverRetryDelays[attempt - 1]);
            if (const auto properties = co_await source.TryGetMediaPropertiesAsync()) {
                title = properties.Title().c_str();
                artist = properties.Artist().c_str();
                album = properties.AlbumTitle().c_str();
                hasProperties = true;
                image = properties.Thumbnail();
            }
        } catch (const hresult_error& error) { mediaError(error.code()); }
        catch (...) { mediaError(); }
        target->post([id, attempt, hasProperties, title = std::move(title), artist = std::move(artist),
                      album = std::move(album), image](State& self) {
            if (id != self.propertiesId) return;
            self.requestingTrack = false;
            if (hasProperties) {
                if (title != self.title || artist != self.artist || album != self.album) {
                    self.clearTrack();
                    ++self.trackId;
                    self.title = title;
                    self.artist = artist;
                    self.album = album;
                }
                if (image && !self.artwork) {
                    self.thumbnail = image;
                    self.thumbnailAttempt = attempt;
                    self.loadCover();
                    return;
                }
            }
            if (!hasProperties && attempt == std::size(coverRetryDelays) &&
                (!self.title.empty() || !self.artist.empty() || self.artwork)) {
                self.clearTrack();
                ++self.trackId;
            } else if (!hasProperties || (!self.artwork && !self.requestedCover)) {
                self.retryTrack(attempt);
            }
        });
    }

    void retryTrack(size_t attempt) {
        if (attempt >= std::size(coverRetryDelays) || requestingTrack || !session) return;
        requestingTrack = true;
        requestTrack(inbox, session, propertiesId, attempt + 1);
    }

    void loadCover() {
        if ((!expanded && !active) || !thumbnail || requestedCover || artwork) return;
        requestedCover = true;
        decodeCover(inbox, thumbnail, ++coverId, propertiesId, thumbnailAttempt);
    }

    void syncCover() {
        if (expanded || active) {
            loadCover();
        } else if (requestedCover) {
            ++coverId;
            requestedCover = false;
            // Keep the decoded image for the current song and only cancel pending work.
        }
    }

    static fire_and_forget decodeCover(std::shared_ptr<Inbox> target,
                                      IRandomAccessStreamReference source, uint64_t id,
                                      uint64_t properties, size_t attempt) {
        try {
            co_await resume_background();
            const auto stream = co_await source.OpenReadAsync();
            const auto decoder = co_await BitmapDecoder::CreateAsync(stream);
            const auto width = decoder.PixelWidth();
            const auto height = decoder.PixelHeight();
            if (!width || !height) throw hresult_error(E_FAIL);
            const double scale = std::min(1.0, 192.0 / std::max(width, height));
            auto result = std::make_shared<Cover>();
            result->width = std::max(1u, static_cast<unsigned>(width * scale));
            result->height = std::max(1u, static_cast<unsigned>(height * scale));
            BitmapTransform transform;
            transform.ScaledWidth(result->width);
            transform.ScaledHeight(result->height);
            transform.InterpolationMode(BitmapInterpolationMode::Fant);
            const auto data = co_await decoder.GetPixelDataAsync(BitmapPixelFormat::Bgra8,
                BitmapAlphaMode::Premultiplied, transform, ExifOrientationMode::IgnoreExifOrientation,
                ColorManagementMode::ColorManageToSRgb);
            const auto bytes = data.DetachPixelData();
            if (bytes.size() != static_cast<size_t>(result->width) * result->height * 4)
                throw hresult_error(E_FAIL);
            result->pixels.assign(bytes.begin(), bytes.end());
            target->post([id, result](State& self) {
                if ((self.expanded || self.active) && id == self.coverId) self.artwork = result;
            });
            co_return;
        } catch (const hresult_error& error) { mediaError(error.code()); }
        catch (...) { mediaError(); }
        target->post([id, properties, attempt, source](State& self) {
            if (id != self.coverId) return;
            self.requestedCover = false;
            if (self.thumbnail != source) {
                self.loadCover();
                return;
            }
            self.thumbnail = nullptr;
            if (self.expanded || self.active) self.retryTrack(properties == self.propertiesId ? attempt : 0);
        });
    }

    Session matchingPlayback(const std::wstring& appId, const std::wstring& executable) const {
        if (!manager) return nullptr;
        const auto filename = executable.substr(executable.find_last_of(L"\\/") + 1);
        const auto stem = filename.substr(0, filename.find_last_of(L'.'));
        const auto same = [](const std::wstring& value, PCWSTR source) {
            return !value.empty() && _wcsicmp(value.c_str(), source) == 0;
        };
        Session match{nullptr};
        bool exactMatch{};
        bool ambiguous{};
        for (const auto& candidate : manager.GetSessions()) {
            const auto source = candidate.SourceAppUserModelId();
            const bool exact = same(appId, source.c_str());
            if (!exact && (!same(filename, source.c_str()) && !same(stem, source.c_str()))) continue;
            if (exactMatch && !exact) continue;
            if (match && exact == exactMatch) {
                ambiguous = true;
                continue;
            }
            match = candidate;
            exactMatch = exact;
            ambiguous = false;
        }
        if (!match || ambiguous) return nullptr;
        const auto info = match.GetPlaybackInfo();
        if (!info) return nullptr;
        const auto controls = info.Controls();
        if (!controls || !(controls.IsPlayPauseToggleEnabled() ||
            (info.PlaybackStatus() == Status::Playing ? controls.IsPauseEnabled() : controls.IsPlayEnabled())))
            return nullptr;
        return match;
    }

    static fire_and_forget send(Session source, Action action, int64_t target) {
        try {
            co_await resume_background();
            bool accepted{};
            switch (action) {
            case Action::Previous: accepted = co_await source.TrySkipPreviousAsync(); break;
            case Action::Next: accepted = co_await source.TrySkipNextAsync(); break;
            case Action::Toggle: {
                const auto info = source.GetPlaybackInfo();
                if (info && info.Controls().IsPlayPauseToggleEnabled()) {
                    accepted = co_await source.TryTogglePlayPauseAsync();
                } else if (info && info.PlaybackStatus() == Status::Playing) {
                    accepted = co_await source.TryPauseAsync();
                } else {
                    accepted = co_await source.TryPlayAsync();
                }
                break;
            }
            case Action::Seek: accepted = co_await source.TryChangePlaybackPositionAsync(target); break;
            }
            if (!accepted) mediaError();
        } catch (const hresult_error& error) { mediaError(error.code()); }
        catch (...) { mediaError(); }
    }
};

Media::Media() : state(std::make_unique<State>()) {}
Media::~Media() { state->inbox->close(); }

bool Media::canToggleForApp(const std::wstring& appId, const std::wstring& executable) const {
    try { return static_cast<bool>(state->matchingPlayback(appId, executable)); }
    catch (const hresult_error& error) { mediaError(error.code()); return false; }
    catch (...) { mediaError(); return false; }
}

bool Media::toggleForApp(const std::wstring& appId, const std::wstring& executable) {
    try {
        if (const auto target = state->matchingPlayback(appId, executable)) {
            State::send(target, Action::Toggle, 0);
            return true;
        }
    } catch (const hresult_error& error) { mediaError(error.code()); }
        catch (...) { mediaError(); }
    return false;
}

void Media::stop() { state->inbox->close(); }

void Media::start(HWND window, UINT message) {
    state->inbox->window = window;
    state->inbox->message = message;
    State::requestManager(state->inbox);
}

void Media::receive() {
    std::vector<State::Task> tasks;
    {
        const std::lock_guard lock(state->inbox->mutex);
        tasks.swap(state->inbox->tasks);
    }
    for (const auto& task : tasks) {
        try { task(*state); } catch (const hresult_error& error) { mediaError(error.code()); }
        catch (...) { mediaError(); }
    }
}

void Media::setExpanded(bool expanded) {
    const bool opening = expanded && !state->expanded;
    state->expanded = expanded;
    state->syncCover();
    if (opening && !state->artwork && !state->thumbnail && !state->requestingTrack) state->refreshTrack();
}

void Media::command(Action action, double fraction) {
    if (!enabled(action)) return;
    const double position = std::lerp(static_cast<double>(state->start),
                                      static_cast<double>(state->end), fraction);
    const auto target = action == Action::Seek
        ? std::clamp(static_cast<int64_t>(std::llround(position)), state->minSeek, state->maxSeek)
        : 0;
    State::send(state->session, action, target);
}

bool Media::enabled(Action action) const {
    if (!state->session) return false;
    switch (action) {
    case Action::Previous: return state->previous;
    case Action::Toggle: return state->toggle;
    case Action::Next: return state->next;
    case Action::Seek: return state->seek;
    }
    return false;
}

std::optional<double> Media::progress() const {
    if (!state->active || state->end <= state->start) return std::nullopt;
    auto position = state->position;
    if (state->isPlaying) {
        const auto elapsed = std::max<int64_t>(0, (winrt::clock::now() - state->updated).count());
        position += static_cast<double>(elapsed) * state->rate;
    }
    const auto start = static_cast<double>(state->start);
    const auto end = static_cast<double>(state->end);
    return std::clamp((position - start) / (end - start), 0.0, 1.0);
}

double Media::durationSeconds() const {
    return (static_cast<double>(state->end) - static_cast<double>(state->start)) / 10000000.0;
}

bool Media::advancing() const {
    if (!state->isPlaying || state->rate == 0.0) return false;
    const auto value = progress();
    return value && (state->rate > 0.0 ? *value < 1.0 : *value > 0.0);
}

bool Media::playing() const { return state->isPlaying; }
bool Media::available() const { return state->active; }
const std::wstring& Media::title() const { return state->title; }
const std::wstring& Media::artist() const { return state->artist; }
std::shared_ptr<const Media::Cover> Media::cover() const { return state->artwork; }
uint64_t Media::revision() const { return state->trackId; }
