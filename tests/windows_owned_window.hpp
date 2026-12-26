#pragma once
#include "maa-capture/Windows/SafeWindows.hpp"

struct OwnedWindow {
    HWND h;
    explicit OwnedWindow(HWND handle) : h(handle) {}
    OwnedWindow(const OwnedWindow&) = delete;
    OwnedWindow& operator=(const OwnedWindow&) = delete;
    ~OwnedWindow() { if (h) DestroyWindow(h); }
};
