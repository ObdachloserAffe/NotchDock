#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "clipboard_budget.h"
#include "lyrics.h"
#include "phone_share.h"
#include "transfer_filenames.h"

#include <algorithm>
#include <array>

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
