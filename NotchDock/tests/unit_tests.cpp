#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "clipboard_budget.h"
#include "clock_glyphs.h"
#include "lyrics.h"
#include "phone_share.h"
#include "transfer_filenames.h"
#include "transfer_request.h"

#include <algorithm>
#include <array>

TEST_CASE("Desktop clock formats dates and twelve-hour times") {
    using namespace desktop_clock;
    CHECK(formatDate(4, L"DECEMBER", 2026) == L"4 DECEMBER, 2026.");
    CHECK(formatDate(14, L"SEPTEMBER", 2018) == L"14 SEPTEMBER, 2018.");
    CHECK(formatTime(11, 14) == L"- 11:14 AM -");
    CHECK(formatTime(21, 5) == L"- 9:05 PM -");
    CHECK(formatTime(0, 0) == L"- 12:00 AM -");
    CHECK(formatTime(12, 0) == L"- 12:00 PM -");
}

TEST_CASE("Desktop clock draws every English and German weekday") {
    constexpr std::wstring_view weekdays[]{
        L"MONDAY", L"TUESDAY", L"WEDNESDAY", L"THURSDAY", L"FRIDAY", L"SATURDAY", L"SUNDAY",
        L"MONTAG", L"DIENSTAG", L"MITTWOCH", L"DONNERSTAG", L"FREITAG", L"SAMSTAG", L"SONNTAG"
    };
    for (const auto weekday : weekdays) {
        CHECK(std::ranges::all_of(weekday, [](wchar_t letter) { return !desktop_clock::strokes(letter).empty(); }));
    }
    CHECK(desktop_clock::strokes(L'\u00C9').empty());
}

TEST_CASE("Upload names decode UTF-8 and replace forbidden characters") {
    using transfer_filenames::uploadName;
    CHECK(uploadName("Gr%C3%BCn%20%2F%20Plan.txt") == L"Gr\u00FCn _ Plan.txt");
    CHECK(uploadName("device%3Astream.txt") == L"device_stream.txt");
    CHECK(uploadName("notes.txt.%20") == L"notes.txt");
    CHECK(uploadName("con.txt") == L"_con.txt");
    CHECK(uploadName("LPT%C2%B2.txt") == L"_LPT\u00B2.txt");
}

TEST_CASE("Upload names reject invalid encoding and enforce size limits") {
    using transfer_filenames::uploadName;
    for (const auto name : {"", "%", "%ZZ", "%FF", ".."}) CHECK(uploadName(name).empty());
    CHECK(uploadName(std::string(180, 'x')).size() == 180);
    CHECK(uploadName(std::string(181, 'x')).empty());
    CHECK(uploadName(std::string(4097, 'x')).empty());
}

TEST_CASE("Download filenames use uppercase byte-wise percent encoding") {
    CHECK(transfer_filenames::encodeFilename("A-z_0.txt") == "A-z_0.txt");
    CHECK(transfer_filenames::encodeFilename("a+b \xC3\xBC;") == "a%2Bb%20%C3%BC%3B");
}

TEST_CASE("LRC parser sorts timestamps and preserves equal-timestamp order") {
    const auto lines = Lyrics::parse(L"[ar:artist]\r\n[00:02.5][00:01.25]First\r\n"
                                     L"[00:01:25]Second\n[01:00]Last");
    REQUIRE(lines.size() == 4);
    CHECK(lines[0].at == doctest::Approx(1.25));
    CHECK(lines[0].text == L"First");
    CHECK(lines[1].at == doctest::Approx(1.25));
    CHECK(lines[1].text == L"Second");
    CHECK(lines[2].at == doctest::Approx(2.5));
    CHECK(lines[3].at == doctest::Approx(60));
}

TEST_CASE("LRC parser skips invalid timestamps and retains an empty timed line") {
    const auto lines = Lyrics::parse(L"[00:60]bad\n[00:01.bad]bad\n[broken\n[00:00]");
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().at == 0);
    CHECK(lines.front().text.empty());
}

TEST_CASE("QR byte encoding is deterministic and respects version 3-L capacity") {
    const auto matrix = PhoneShare::encode("http://192.168.1.1/test");
    CHECK(matrix == PhoneShare::encode("http://192.168.1.1/test"));
    CHECK(matrix != PhoneShare::encode("http://192.168.1.1/rest"));
    const auto module = [&](int x, int y) { return matrix[y * PhoneShare::qrSize + x]; };
    for (const int x : {3, 25}) {
        CHECK(module(x, 3));
        CHECK_FALSE(module(x - 2, 3));
        CHECK(module(x - 3, 3));
    }
    CHECK(module(3, 25));
    CHECK(module(22, 22));
    CHECK(std::ranges::any_of(PhoneShare::encode(std::string(53, 'x')), [](bool dark) { return dark; }));
    CHECK(std::ranges::none_of(PhoneShare::encode(std::string(54, 'x')), [](bool dark) { return dark; }));
}

TEST_CASE("Clipboard budget counts payload, preview and title bytes") {
    ClipboardHistory::Entry entry{};
    entry.data.resize(3);
    entry.preview.resize(4);
    entry.title = L"Title";
    entry.detail = L"Info";
    CHECK(clipboard_budget::bytesUsed(entry) == 7 + 9 * sizeof(wchar_t));
}

TEST_CASE("Clipboard budget keeps the newest prefix within count and byte limits") {
    using namespace clipboard_budget;
    const auto bytes = [](size_t value) { return value; };
    CHECK(retainedCount(std::array<size_t, 0>{}, bytes) == 0);
    CHECK(retainedCount(std::array<size_t, maxCount + 1>{}, bytes) == maxCount);
    CHECK(retainedCount(std::array{maxHistory - 1, size_t{1}, size_t{1}}, bytes) == 2);
    CHECK(retainedCount(std::array{maxHistory + 1, size_t{1}}, bytes) == 0);
}

TEST_CASE("Transfer requests accept browser routes and a partially received upload") {
    using transfer_request::parse;
    const auto download = parse("GET /session/0 HTTP/1.1\r\nHost: local\r\nCookie: nd_session=example\r\n\r\n");
    REQUIRE(download);
    CHECK_FALSE(download->post);
    CHECK(download->target == "/session/0");
    const auto pair = parse("POST /session/pair HTTP/1.1\r\nHost: local\r\n"
                            "Origin: http://local\r\nX-NotchDock-Code: 123456\r\nContent-Length: 0\r\n\r\n");
    REQUIRE(pair);
    CHECK(pair->pin == "123456");
    const auto upload = parse("POST /session/upload HTTP/1.1\r\nHost: local\r\n"
                              "Content-Length: \t3 \r\nX-NotchDock-Filename: a.txt\r\n\r\nab");
    REQUIRE(upload);
    CHECK(upload->post);
    CHECK(upload->contentLength == 3);
    CHECK(upload->filename == "a.txt");
    CHECK(upload->body == "ab");
}

TEST_CASE("Transfer requests reject missing, malformed and ambiguous headers") {
    using transfer_request::parse;
    for (const auto fields : {"Host local", "Host : local", ": local", "Host: ",
                             "Host: local\r\n continued", "Host: lo\ncal",
                             "Host: local\r\nhOsT: other",
                             "Host: local\r\nX-NotchDock-Filename: a\r\nx-notchdock-filename: b",
                             "Host: local\r\nContent-Length: 0\r\ncontent-length: 0",
                             "Host: local\r\nContent-Length: +0",
                             "Host: local\r\nContent-Length: 18446744073709551616",
                             "Host: local\r\nTransfer-Encoding: chunked"}) {
        CAPTURE(fields);
        CHECK_FALSE(parse(std::string("POST /session/upload HTTP/1.1\r\n") + fields + "\r\n\r\n"));
    }
    CHECK_FALSE(parse("GET /session HTTP/1.1\r\n\r\n"));
    CHECK_FALSE(parse("GET /session HTTP/1.1\r\nHost: local\r\n"));
    CHECK_FALSE(parse("POST /session/upload HTTP/1.1\r\nHost: local\r\nContent-Length: 1\r\n\r\nab"));
}

TEST_CASE("Transfer requests reject headers beyond the receive limit") {
    const std::string prefix = "GET /session HTTP/1.1\r\nHost: local\r\nX-Padding: ";
    const std::string end = "\r\n\r\n";
    const auto room = transfer_request::maxHeaderBytes - prefix.size() - end.size();
    CHECK(transfer_request::parse(prefix + std::string(room, 'x') + end));
    CHECK_FALSE(transfer_request::parse(prefix + std::string(room + 1, 'x') + end));
}

TEST_CASE("Transfer requests accept only plain transfer paths") {
    for (const auto path : {"/session/../upload", "/session/%2e%2e/upload", "/session/..\\upload",
                           "http://local/session", "/session?q=1"}) {
        CAPTURE(path);
        CHECK_FALSE(transfer_request::parse(std::string("GET ") + path + " HTTP/1.1\r\nHost: local\r\n\r\n"));
    }
}

TEST_CASE("Transfer PIN matching requires all six digits to agree") {
    CHECK(transfer_request::pinMatches("012345", "012345"));
    CHECK_FALSE(transfer_request::pinMatches("112345", "012345"));
    CHECK_FALSE(transfer_request::pinMatches("012344", "012345"));
    CHECK_FALSE(transfer_request::pinMatches("01234", "012345"));
    CHECK_FALSE(transfer_request::pinMatches("0123450", "012345"));
}
