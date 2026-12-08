#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <commctrl.h>
#include <string>

#include "ui/app_window.hpp"

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrev*/, LPWSTR lpCmdLine, int nCmdShow) {
    // Enable Per-Monitor V2 DPI awareness if available
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);

    Gdiplus::GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    if (Gdiplus::GdiplusStartup(&gdiToken, &gdiInput, nullptr) != Gdiplus::Ok) {
        MessageBoxW(nullptr, L"GDI+ 初始化失败。", L"错误", MB_OK | MB_ICONERROR);
        return 1;
    }

    w7::GameKind initial = w7::GameKind::Lobby;
    std::wstring cmd(lpCmdLine ? lpCmdLine : L"");
    if (cmd.find(L"--solitaire") != std::wstring::npos) initial = w7::GameKind::Solitaire;
    else if (cmd.find(L"--spider") != std::wstring::npos) initial = w7::GameKind::Spider;
    else if (cmd.find(L"--freecell") != std::wstring::npos) initial = w7::GameKind::FreeCell;
    else if (cmd.find(L"--minesweeper") != std::wstring::npos) initial = w7::GameKind::Minesweeper;

    int exitCode = 0;
    {
        w7::AppWindow app;
        if (app.create(hInstance, nCmdShow, initial)) {
            exitCode = app.runMessageLoop();
        } else {
            MessageBoxW(nullptr, L"创建主窗口失败。", L"错误", MB_OK | MB_ICONERROR);
            exitCode = 1;
        }
    }

    Gdiplus::GdiplusShutdown(gdiToken);
    return exitCode;
}
