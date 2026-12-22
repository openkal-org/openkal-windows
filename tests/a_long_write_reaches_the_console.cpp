// One write to a console is shown whole, whatever its length (openxlings/xlings#794, 0.24.5): the
// text of a write was converted in chunks twice as long as what they were converted into, and a
// write of more than 2048 characters failed with nothing shown. The console is this test's own, and
// what it shows is read back from its screen.
#include "../src/win32.h"
#include <openkal/stream.h>
#include <openkal/types.h>
import std;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

extern "C" {
OKW_IMPORT BOOL OKW_API AllocConsole(void);
OKW_IMPORT BOOL OKW_API FreeConsole(void);
OKW_IMPORT BOOL OKW_API ReadConsoleOutputCharacterW(HANDLE, wchar_t*, DWORD, COORD_, DWORD*);
}

UTest a_long_write_reaches_the_console{"a_long_write_reaches_the_console", [] {
    FreeConsole();
    if (!AllocConsole()) skip("no console could be allocated; not observed");
    HANDLE out = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             nullptr, OPEN_EXISTING, 0, nullptr);
    if (out == INVALID_HANDLE_VALUE) skip("the console's output could not be opened; not observed");
    const kal_stream console{reinterpret_cast<kal_uintptr>(out)};
    // What stands at the beginning of the line the cursor is on.
    const auto line = [&] {
        CONSOLE_SCREEN_BUFFER_INFO_ info{};
        std::wstring text(12, L' ');
        DWORD read = 0;
        const bool known = GetConsoleScreenBufferInfo(out, &info) != 0;
        const COORD_ at{0, static_cast<short>(known ? info.dwCursorPosition.Y : 0)};
        ReadConsoleOutputCharacterW(out, text.data(), static_cast<DWORD>(text.size()), at, &read);
        return text;
    };
    // The lengths about the chunk, the two of the report (2,100 and 8,115), and a character of two
    // bytes that a chunk ends inside.
    int number = 0;
    for (const std::size_t length : {std::size_t{2047}, std::size_t{2048}, std::size_t{2049}, std::size_t{2100}, std::size_t{4096},
                                     std::size_t{4097}, std::size_t{8115}}) {
        for (const std::string_view filler : {"a", "\xC3\xA9"}) {
            const std::string mark = std::format("end-{:02}", number++);
            std::string text(length % filler.size(), 'x');
            while (text.size() < length) text += filler;
            text += "\r\n" + mark;
            const auto written = kal_stream_write(console, text.data(), text.size());
            expect(written == static_cast<kal_intptr>(text.size())) << length << " bytes: " << written;
            const auto shown = line();
            expect(std::equal(mark.begin(), mark.end(), shown.begin(), [](char a, wchar_t b) { return static_cast<wchar_t>(a) == b; }))
                << length << " bytes: the end of the text is not on the screen";
        }
    }
    FreeConsole();
}};
