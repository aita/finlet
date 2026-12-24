/* The tests' windows open on a desktop of their own, so that they neither show nor take the
   user's keyboard. With FINLET_TEST_ON_SCREEN set they open on the user's: input methods work only
   there. Included after <windows.h>. */
#ifndef FINLET_WINDOW_TESTS_DESKTOP_HPP
#define FINLET_WINDOW_TESTS_DESKTOP_HPP

inline void own_desktop() {
    static const bool done = [] {
        if (GetEnvironmentVariableW(L"FINLET_TEST_ON_SCREEN", nullptr, 0) > 0) return false;
        HDESK d = CreateDesktopW(L"FinletTests", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        return d && SetThreadDesktop(d);
    }();
    (void)done;
}

#endif
