#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <imm.h>
#include <ole2.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "check.hpp"
#include "desktop.hpp"
#include "finlet/bitmap.hpp"
#include "finlet/router.hpp"
#include "finlet/window.hpp"

using namespace finlet;

namespace {

struct Fixture {
    std::unique_ptr<WindowSystem> system;
    HWND hwnd = nullptr;

    Fixture() {
        own_desktop();
        system = make_window_system();
        CHECK(system != nullptr);
        if (!system) return;
        CHECK(system->open({.title = "test", .rect = {50, 60, 300, 200}}));
        hwnd = static_cast<HWND>(system->native(0).window);
        events();
    }
    std::vector<Event> events() {
        std::vector<Event> out;
        for (Event e; system->poll(e);) out.push_back(e);
        return out;
    }
    /* The events of one type that a message makes. */
    std::vector<Event> send(UINT msg, WPARAM wp, LPARAM lp, EventType type) {
        SendMessageW(hwnd, msg, wp, lp);
        std::vector<Event> out = events();
        std::erase_if(out, [type](const Event &e) { return e.type != type; });
        return out;
    }
    float scale() const { return system->window_scale(0); }
    LPARAM at(float x, float y) const {
        return MAKELPARAM(std::lround(x * scale()), std::lround(y * scale()));
    }
};

LPARAM key_bits(unsigned scan, bool extended = false, bool repeat = false, bool up = false) {
    return static_cast<LPARAM>(1u | scan << 16 | (extended ? 1u << 24 : 0) | (repeat || up ? 1u << 30 : 0) |
                               (up ? 1u << 31 : 0));
}

}  // namespace

TEST(a_window_has_the_size_asked_for) {
    Fixture f;
    basic::Vec2 size = f.system->window_size(0);
    CHECK_NEAR(size.x, 300, 1);
    CHECK_NEAR(size.y, 200, 1);
    CHECK(f.system->window_shown(0));
    CHECK(f.system->native(0).kind == NativeWindow::Kind::win32);
    CHECK(f.system->native(7).window == nullptr);
    CHECK(!f.system->open({}));                       // there is one
    CHECK(make_window_system() == nullptr);           // and one system
    basic::Rect area = f.system->work_area(0);
    CHECK(area.w > 300 && area.h > 200 && area.x < 0);
}

TEST(resizing_a_window_tells) {
    Fixture f;
    f.system->set_window_rect(0, {10, 20, 400, 250});
    auto all = f.events();
    auto e = std::find_if(all.begin(), all.end(), [](const Event &x) { return x.type == EventType::window_resize; });
    CHECK(e != all.end());
    if (e != all.end()) {
        CHECK_NEAR(e->size.x, 400, 1);
        CHECK_NEAR(e->size.y, 250, 1);
    }
    CHECK_EQ(f.send(WM_CLOSE, 0, 0, EventType::window_close).size(), 1);
    CHECK(f.system->window_shown(0));                 // the program closes it
}

TEST(the_mouse_gives_events) {
    Fixture f;
    SendMessageW(f.hwnd, WM_MOUSEMOVE, 0, f.at(20, 30));
    auto all = f.events();
    CHECK(all.size() >= 2);
    CHECK(all[0].type == EventType::pointer_enter && all[1].type == EventType::pointer_move);
    CHECK_NEAR(all[1].pos.x, 20, 1);
    CHECK_NEAR(all[1].pos.y, 30, 1);
    auto down = f.send(WM_LBUTTONDOWN, MK_LBUTTON, f.at(20, 30), EventType::pointer_down);
    CHECK(down.size() == 1 && down[0].button == PointerButton::left && down[0].pressure == 1.0f);
    CHECK(GetCapture() == f.hwnd);
    auto away = f.send(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(-40, -10), EventType::pointer_move);
    CHECK(!away.empty() && away[0].pos.x < 0);
    CHECK_EQ(f.send(WM_LBUTTONUP, 0, f.at(20, 30), EventType::pointer_up).size(), 1);
    CHECK(GetCapture() == nullptr);
    CHECK_EQ(f.send(WM_LBUTTONUP, 0, f.at(20, 30), EventType::pointer_up).size(), 0);   // its press was not ours
    // Another window takes the mouse during a press.
    f.send(WM_RBUTTONDOWN, MK_RBUTTON, f.at(5, 5), EventType::pointer_down);
    ReleaseCapture();
    auto rest = f.events();
    CHECK(std::any_of(rest.begin(), rest.end(), [](const Event &e) { return e.type == EventType::pointer_cancel; }));
    // (The system may have told already: the real mouse is elsewhere.)
    auto left = f.send(WM_MOUSELEAVE, 0, 0, EventType::pointer_leave);
    CHECK(left.size() <= 1);
    CHECK_EQ(f.send(WM_MOUSELEAVE, 0, 0, EventType::pointer_leave).size(), 0);
    auto x2 = f.send(WM_XBUTTONDOWN, MAKEWPARAM(MK_XBUTTON2, XBUTTON2), f.at(5, 5), EventType::pointer_down);
    CHECK(x2.size() == 1 && x2[0].button == PointerButton::x2);
}

TEST(the_wheel_scrolls_up_and_right_for_positive_turns) {
    Fixture f;
    auto up = f.send(WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0, EventType::wheel);
    CHECK(up.size() == 1 && up[0].delta.y > 0 && up[0].delta.x == 0 && !up[0].precise);
    auto side = f.send(WM_MOUSEHWHEEL, MAKEWPARAM(0, 30), 0, EventType::wheel);
    CHECK(side.size() == 1 && side[0].delta.x > 0 && side[0].precise);
}

TEST(keys_are_places_on_the_keyboard) {
    Fixture f;
    auto a = f.send(WM_KEYDOWN, 'A', key_bits(0x1E), EventType::key_down);
    CHECK(a.size() == 1 && a[0].key == Key::a && !a[0].repeat && a[0].codepoint == U'a');
    a = f.send(WM_KEYDOWN, 'A', key_bits(0x1E, false, true), EventType::key_down);
    CHECK(a.size() == 1 && a[0].repeat);
    a = f.send(WM_KEYUP, 'A', key_bits(0x1E, false, false, true), EventType::key_up);
    CHECK(a.size() == 1 && a[0].key == Key::a && !a[0].repeat);
    struct {
        WPARAM vk;
        unsigned scan;
        bool extended;
        Key key;
    } keys[] = {{VK_LEFT, 0x4B, true, Key::left},       {VK_NUMPAD4, 0x4B, false, Key::kp_4},
                {VK_RETURN, 0x1C, false, Key::enter},   {VK_RETURN, 0x1C, true, Key::kp_enter},
                {VK_CONTROL, 0x1D, true, Key::right_ctrl}, {VK_DELETE, 0x53, true, Key::delete_},
                {VK_F12, 0x58, false, Key::f12},        {VK_F13, 0x64, false, Key::f13},
                {VK_TAB, 0x0F, false, Key::tab},        {VK_NUMLOCK, 0x45, true, Key::num_lock},
                {VK_PAUSE, 0x45, false, Key::pause}};
    for (auto &k : keys) {
        auto e = f.send(WM_KEYDOWN, k.vk, key_bits(k.scan, k.extended), EventType::key_down);
        CHECK(e.size() == 1 && e[0].key == k.key);
    }
    // Alt with a letter comes as a system key; a key an input method used does not come.
    CHECK_EQ(f.send(WM_SYSKEYDOWN, 'F', key_bits(0x21), EventType::key_down).size(), 1);
    CHECK_EQ(f.send(WM_KEYDOWN, VK_PROCESSKEY, key_bits(0x1E), EventType::key_down).size(), 0);
}

TEST(text_comes_while_a_field_asks_for_it) {
    Fixture f;
    CHECK_EQ(f.send(WM_CHAR, 'a', 0, EventType::text).size(), 0);
    f.system->start_text_input(0, TextInputKind::text, {10, 10, 1, 20});
    auto t = f.send(WM_CHAR, 'a', 0, EventType::text);
    CHECK(t.size() == 1 && t[0].text == "a");
    CHECK_EQ(f.send(WM_CHAR, '\r', 0, EventType::text).size(), 0);
    CHECK_EQ(f.send(WM_CHAR, 0xD83D, 0, EventType::text).size(), 0);     // an emoji in two halves
    t = f.send(WM_CHAR, 0xDE00, 0, EventType::text);
    CHECK(t.size() == 1 && t[0].text == "\xF0\x9F\x98\x80");
    HIMC on = ImmGetContext(f.hwnd);
    f.system->stop_text_input(0);
    CHECK(ImmGetContext(f.hwnd) == nullptr);          // keys do not go to an input method now
    f.system->start_text_input(0, TextInputKind::password, {});
    CHECK(ImmGetContext(f.hwnd) == nullptr);
    if (on) ImmReleaseContext(f.hwnd, on);
}

TEST(an_input_method_composes) {
    Fixture f;
    f.system->start_text_input(0, TextInputKind::text, {40, 30, 1, 20});
    HIMC c = ImmGetContext(f.hwnd);
    if (!c) {
        std::printf("  no input method here: not tested\n");
        return;
    }
    SendMessageW(f.hwnd, WM_IME_STARTCOMPOSITION, 0, 0);
    CANDIDATEFORM form{};
    if (ImmGetCandidateWindow(c, 0, &form)) {
        CHECK_EQ(form.dwStyle, CFS_EXCLUDE);
        CHECK_NEAR(form.rcArea.left, 40 * f.scale(), 1);
        CHECK_NEAR(form.rcArea.bottom, 50 * f.scale(), 1);
    }
    wchar_t kana[] = L"\u304B\u306A";
    if (ImmSetCompositionStringW(c, SCS_SETSTR, kana, sizeof kana - sizeof(wchar_t), nullptr, 0)) {
        auto all = f.events();
        auto e = std::find_if(all.begin(), all.end(), [](const Event &x) { return x.type == EventType::composition; });
        CHECK(e != all.end() && e->text == "\u304B\u306A");
        ImmNotifyIME(c, NI_COMPOSITIONSTR, CPS_COMPLETE, 0);
        all = f.events();
        e = std::find_if(all.begin(), all.end(), [](const Event &x) { return x.type == EventType::text; });
        CHECK(e != all.end() && e->text == "\u304B\u306A");
    } else {
        std::printf("  the input method takes no text from a program: only its window was tested\n");
    }
    ImmReleaseContext(f.hwnd, c);
    auto end = f.send(WM_IME_ENDCOMPOSITION, 0, 0, EventType::composition);
    CHECK(end.empty() || end.back().text.empty());
}

TEST(popups_and_windows_of_a_window) {
    Fixture f;
    CHECK_EQ(f.system->create_window({.rect = {0, 0, 50, 50}, .parent = 99, .popup = true}), 0);
    WindowId tool = f.system->create_window({.title = "tool", .rect = {30, 40, 120, 80}, .parent = 0});
    WindowId menu = f.system->create_window({.rect = {5, 6, 70, 90}, .parent = tool, .popup = true});
    CHECK(tool != 0 && menu != 0 && tool != menu);
    basic::Vec2 size = f.system->window_size(menu);
    CHECK_NEAR(size.x, 70, 1);
    CHECK_NEAR(size.y, 90, 1);
    auto hwnd = [&](WindowId id) { return static_cast<HWND>(f.system->native(id).window); };
    POINT a{0, 0}, b{0, 0};
    ClientToScreen(hwnd(tool), &a);
    ClientToScreen(hwnd(menu), &b);
    CHECK_NEAR(b.x - a.x, 5 * f.scale(), 1);
    CHECK_NEAR(b.y - a.y, 6 * f.scale(), 1);
    CHECK(GetWindow(hwnd(menu), GW_OWNER) == hwnd(tool));
    SetWindowPos(hwnd(tool), nullptr, a.x + 40, a.y + 25, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    a = b = {0, 0};                                   // its menu goes with it
    ClientToScreen(hwnd(tool), &a);
    ClientToScreen(hwnd(menu), &b);
    CHECK_NEAR(b.x - a.x, 5 * f.scale(), 1);
    CHECK_NEAR(b.y - a.y, 6 * f.scale(), 1);
    CHECK_EQ(SendMessageW(hwnd(menu), WM_MOUSEACTIVATE, 0, 0), MA_NOACTIVATE);
    f.system->destroy_window(tool);                   // its menu goes with it
    CHECK(f.system->native(tool).window == nullptr && f.system->native(menu).window == nullptr);
    for (const Event &e : f.events()) CHECK_EQ(e.window, 0);
    f.system->destroy_window(0);                      // the main one stays
    CHECK(f.system->native(0).window != nullptr);
}

TEST(tool_windows_and_points_between_windows) {
    Fixture f;
    WindowId tool = f.system->create_window({.title = "t", .rect = {30, 40, 120, 80}, .parent = 0, .tool = true});
    auto hwnd = [&](WindowId id) { return static_cast<HWND>(f.system->native(id).window); };
    CHECK(tool != 0 && GetWindow(hwnd(tool), GW_OWNER) == f.hwnd);
    CHECK((GetWindowLongPtrW(hwnd(tool), GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0);
    f.system->set_window_rect(tool, {50, 60, 130, 90});
    basic::Vec2 at{3, 4};
    CHECK(f.system->map_point(tool, 0, at));
    CHECK_NEAR(at.x, 53, 1);
    CHECK_NEAR(at.y, 64, 1);
    CHECK(f.system->map_point(0, tool, at));
    CHECK_NEAR(at.x, 3, 1);
    CHECK_NEAR(at.y, 4, 1);
    CHECK(!f.system->map_point(0, 99, at) && !f.system->map_point(99, 0, at));
    f.system->destroy_window(tool);
}

TEST(files_are_dropped_on_a_window) {
    Fixture f;
    // (Where the system keeps what RegisterDragDrop got.)
    auto *target = static_cast<IDropTarget *>(GetPropW(f.hwnd, L"OleDropTargetInterface"));
    CHECK(target != nullptr);
    if (!target) return;
    IDataObject *data = nullptr;
    CHECK(SUCCEEDED(SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_IDataObject, reinterpret_cast<void **>(&data))));
    if (!data) return;
    const auto screen = [&](float x, float y) {
        POINT p{std::lround(x * f.scale()), std::lround(y * f.scale())};
        ClientToScreen(f.hwnd, &p);
        return POINTL{p.x, p.y};
    };
    DWORD effect = DROPEFFECT_COPY | DROPEFFECT_MOVE;
    target->DragEnter(data, 0, screen(20, 30), &effect);      // no files in it
    CHECK_EQ(effect, DROPEFFECT_NONE);
    target->DragLeave();
    CHECK(f.events().empty());

    constexpr wchar_t names[] = L"C:\\a b.png\0C:\\\u7D75.png\0";
    HGLOBAL memory = GlobalAlloc(GHND, sizeof(DROPFILES) + sizeof names);
    auto *drop = static_cast<DROPFILES *>(GlobalLock(memory));
    drop->pFiles = sizeof(DROPFILES);
    drop->fWide = TRUE;
    std::copy(std::begin(names), std::end(names), reinterpret_cast<wchar_t *>(drop + 1));
    GlobalUnlock(memory);
    FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    medium.tymed = TYMED_HGLOBAL;
    medium.hGlobal = memory;
    CHECK(SUCCEEDED(data->SetData(&format, &medium, TRUE)));

    effect = DROPEFFECT_COPY | DROPEFFECT_MOVE;
    target->DragEnter(data, 0, screen(20, 30), &effect);
    CHECK_EQ(effect, DROPEFFECT_COPY);
    target->DragOver(0, screen(20, 30), &effect);             // it did not move
    auto all = f.events();
    CHECK(all.size() == 1 && all[0].type == EventType::files_over);
    if (!all.empty()) CHECK_NEAR(all[0].pos.x, 20, 1);
    target->DragLeave();
    all = f.events();
    CHECK(all.size() == 1 && all[0].type == EventType::files_leave);
    effect = DROPEFFECT_COPY;
    target->DragEnter(data, 0, screen(20, 30), &effect);
    f.events();
    effect = DROPEFFECT_COPY;
    target->Drop(data, 0, screen(40, 50), &effect);
    all = f.events();
    CHECK(all.size() == 2 && all.back().type == EventType::files_drop);
    if (!all.empty()) {
        CHECK(all.back().text == "C:\\a b.png\nC:\\\xE7\xB5\xB5.png");
        CHECK_NEAR(all.back().pos.y, 50, 1);
    }
    data->Release();
}

/* The system's own dialog, which another thread fills in as a user would. */
TEST(the_dialog_asks_for_files_and_folders) {
    // In a process of its own: the shell's threads stay after a dialog, and would keep the
    // clipboard from the test of that.
    if (!GetEnvironmentVariableW(L"FINLET_TEST_DIALOG", nullptr, 0)) {
        wchar_t self[MAX_PATH];
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        std::wstring command = L"\"" + std::wstring(self) + L"\" the_dialog_asks_for_files_and_folders";
        STARTUPINFOW how{};
        how.cb = sizeof how;
        PROCESS_INFORMATION child{};
        SetEnvironmentVariableW(L"FINLET_TEST_DIALOG", L"1");
        const BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &how, &child);
        SetEnvironmentVariableW(L"FINLET_TEST_DIALOG", nullptr);
        CHECK(started);
        if (!started) return;
        DWORD code = 1;
        if (WaitForSingleObject(child.hProcess, 60000) != WAIT_OBJECT_0) TerminateProcess(child.hProcess, 1);
        WaitForSingleObject(child.hProcess, 5000);
        GetExitCodeProcess(child.hProcess, &code);
        CHECK_EQ(code, 0);
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
        return;
    }
    Fixture f;
    wchar_t temp[MAX_PATH], folder[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    wsprintfW(folder, L"%sfinlet-dialog-%lu", temp, GetCurrentProcessId());
    CreateDirectoryW(folder, nullptr);
    const std::wstring at = folder;
    for (const wchar_t *name : {L"\\a b.txt", L"\\c.txt"})
        CloseHandle(CreateFileW((at + name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
    const HDESK desktop = GetThreadDesktop(GetCurrentThreadId());

    const auto ask = [&](FileDialog::Ask what, const wchar_t *type, int button) {
        FileDialog d;
        d.ask = what;
        char start[MAX_PATH * 3];
        WideCharToMultiByte(CP_UTF8, 0, folder, -1, start, sizeof start, nullptr, nullptr);
        for (char *c = start; *c; ++c)
            if (*c == '\\') *c = '/';    // (either way round)
        d.folder = start;
        std::atomic<bool> over = false;
        std::thread user([&] {
            SetThreadDesktop(desktop);
            const DWORD own = GetCurrentProcessId();
            for (int i = 0; i < 300 && !over; ++i, Sleep(50)) {
                DWORD process = 0;
                HWND dialog = FindWindowW(L"#32770", nullptr);
                if (!dialog || !IsWindowVisible(dialog)) continue;
                GetWindowThreadProcessId(dialog, &process);
                if (process != own) continue;
                Sleep(200);    // (its name field is not ready at once)
                if (type) SendMessageW(GetDlgItem(dialog, 0x47C), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(type));
                PostMessageW(dialog, WM_COMMAND, static_cast<WPARAM>(button), 0);
                Sleep(700);
            }
        });
        Vector<std::string> got = f.system->ask_files(d);
        over = true;
        user.join();
        for (std::string &s : got) s = s.substr(s.rfind('\\') + 1);
        return got;
    };
    using Ask = FileDialog::Ask;
    CHECK(ask(Ask::open, nullptr, IDCANCEL).empty());
    CHECK((ask(Ask::open, L"c.txt", IDOK) == Vector<std::string>{"c.txt"}));    // (it started in the folder)
    Vector<std::string> both = ask(Ask::open_several, L"\"a b.txt\" \"c.txt\"", IDOK);
    std::sort(both.begin(), both.end());
    CHECK((both == Vector<std::string>{"a b.txt", "c.txt"}));
    const Vector<std::string> chosen = ask(Ask::folder, nullptr, IDOK);    // the one it started in
    CHECK(chosen.size() == 1 && chosen[0].starts_with("finlet-dialog-"));

    for (const wchar_t *name : {L"\\a b.txt", L"\\c.txt"}) DeleteFileW((at + name).c_str());
    RemoveDirectoryW(folder);
}

TEST(the_loop_sleeps_and_wakes) {
    Fixture f;
    double start = f.system->now();
    f.system->wait(0.05);
    CHECK(f.system->now() - start < 5.0);
    f.system->wake();
    f.system->wait(-1.0);                             // returns, or the test hangs
    CHECK(!f.system->open_url("C:\\Windows\\System32\\calc.exe"));
    CHECK(!f.system->open_url("file:///C:/x"));
}

TEST(a_frame_is_drawn_while_a_window_is_dragged) {
    Fixture f;
    int frames = 0;
    f.system->set_frame([](void *n) { ++*static_cast<int *>(n); }, &frames);
    SendMessageW(f.hwnd, WM_ENTERSIZEMOVE, 0, 0);
    SendMessageW(f.hwnd, WM_TIMER, 1, 0);
    CHECK_EQ(frames, 1);
    SendMessageW(f.hwnd, WM_EXITSIZEMOVE, 0, 0);
    SendMessageW(f.hwnd, WM_TIMER, 1, 0);
    CHECK_EQ(frames, 1);
}

TEST(the_system_has_fonts) {
    CHECK(!system_ui_fonts().empty());
    CHECK(system_monospace_font().has_value());
}

/* The last one, as OLE does not take the change. On a window station of its own: the clipboard is the station's, and the user's is left alone. */
TEST(the_clipboard_takes_text_and_pictures) {
    HWINSTA before = GetProcessWindowStation();
    HWINSTA station = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
    if (!station || !SetProcessWindowStation(station)) {
        std::printf("  no window station of its own: not tested\n");
        if (station) CloseWindowStation(station);
        return;
    }
    HDESK desktop = CreateDesktopW(L"FinletClipboard", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    std::thread([&] {
        if (!desktop || !SetThreadDesktop(desktop)) return CHECK(false);
        auto system = make_window_system();
        CHECK(system && system->open({.title = "test", .rect = {0, 0, 100, 100}}));
        const auto ask = [&](EventType type) {
            if (type == EventType::clipboard_text) system->request_clipboard_text(0);
            else CHECK(system->request_clipboard_image(0));
            std::string got = "?";
            for (Event e; system->poll(e);)
                if (e.type == type) got = e.text;
            return got;
        };
        // While the screen is locked, Windows refuses every clipboard to every program.
        const auto opened = [] {
            for (int i = 0; i < 20; ++i, Sleep(25)) {
                if (OpenClipboard(nullptr)) return true;
                if (GetLastError() != ERROR_ACCESS_DENIED || GetOpenClipboardWindow()) {
                    CHECK(!"the clipboard opens");
                    return false;
                }
            }
            std::printf("  the system refuses the clipboard (a locked screen?): not tested\n");
            return false;
        };
        if (!opened()) return;    // (it may have what an earlier run left)
        EmptyClipboard();
        CloseClipboard();
        CHECK(ask(EventType::clipboard_image).empty());
        system->set_clipboard_text("a\n\xE7\xB5\xB5");
        CHECK(ask(EventType::clipboard_text) == "a\n\xE7\xB5\xB5");
        CHECK(ask(EventType::clipboard_image).empty());

        // A BMP of one blue pixel; any bytes do for the PNG.
        std::string bmp(58, '\0');
        const auto put = [&](std::size_t at, char v) { bmp[at] = v; };
        put(0, 'B'), put(1, 'M'), put(2, 58), put(10, 54), put(14, 40), put(18, 1), put(22, 1), put(26, 1), put(28, 24);
        put(34, 4), put(54, '\xFF');
        CHECK(system->set_clipboard_image({"png", bmp}));
        CHECK(ask(EventType::clipboard_image).starts_with("png"));
        CHECK(ask(EventType::clipboard_text).empty());

        // Another program has only the bitmap.
        if (!opened()) return;
        EmptyClipboard();
        HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, bmp.size() - 14);
        std::copy(bmp.begin() + 14, bmp.end(), static_cast<char *>(GlobalLock(data)));
        GlobalUnlock(data);
        SetClipboardData(CF_DIB, data);
        CloseClipboard();
        const std::string got = ask(EventType::clipboard_image);
        const Bitmap b = Bitmap::decode({reinterpret_cast<const std::uint8_t *>(got.data()), got.size()});
        CHECK(b.width() == 1 && b.height() == 1 && b.pixels()[2] == 255 && b.pixels()[0] == 0);
    }).join();
    SetProcessWindowStation(before);
    if (desktop) CloseDesktop(desktop);
    CloseWindowStation(station);
}
