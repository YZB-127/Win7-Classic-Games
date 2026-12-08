#include "ui/app_window.hpp"
#include "common/card_renderer.hpp"

#include <commctrl.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <thread>
#include <sstream>
#include <cmath>

namespace w7 {

namespace {

enum CommandId : WORD {
    IDM_LOBBY = 1001,
    IDM_NEW_GAME = 1002,
    IDM_RESTART = 1003,
    IDM_UNDO = 1004,
    IDM_AUTOCOMPLETE = 1005,
    IDM_FREECELL_DEAL = 1006,
    IDM_MINE_CUSTOM = 1007,
    IDM_EXIT = 1009,

    IDM_GAME_SOLITAIRE = 1101,
    IDM_GAME_SPIDER = 1102,
    IDM_GAME_FREECELL = 1103,
    IDM_GAME_MINESWEEPER = 1104,

    IDM_MODE_BASE = 1200, // 1200..1209

    IDM_VIEW_ZOOM_IN = 1250,
    IDM_VIEW_ZOOM_OUT = 1251,
    IDM_VIEW_ZOOM_RESET = 1252,

    IDM_AI_HINT = 1301,
    IDM_AI_STEP = 1302,
    IDM_AI_AUTOPLAY = 1303,
    IDM_AI_ANALYZE = 1304,
    IDM_LOCAL_HINT = 1305,
    IDM_TOGGLE_SIDEBAR = 1306,
    IDM_AI_SETTINGS = 1307,

    IDM_HELP_RULES = 1401,
    IDM_HELP_ABOUT = 1402,

    IDC_BTN_AI_HINT = 2001,
    IDC_BTN_AI_STEP = 2002,
    IDC_BTN_AI_AUTOPLAY = 2003,
    IDC_BTN_AI_ANALYZE = 2004,
    IDC_BTN_LOCAL_HINT = 2005,
    IDC_BTN_AI_SETTINGS = 2006,
    IDC_BTN_CLEAR_LOG = 2007,
    IDC_EDT_AI_LOG = 2008,
    IDC_EDT_AI_INPUT = 2009,
    IDC_BTN_AI_SEND = 2010
};

std::wstring normalizeNewlinesForEdit(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 32);
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\n' && (i == 0 || s[i - 1] != L'\r')) {
            out += L"\r\n";
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

struct ModalDialogLoop {
    HWND owner = nullptr;
    HWND dlg = nullptr;
    bool done = false;
    bool accepted = false;

    void run() {
        EnableWindow(owner, FALSE);
        ShowWindow(dlg, SW_SHOW);
        UpdateWindow(dlg);
        MSG msg{};
        while (!done && GetMessageW(&msg, nullptr, 0, 0)) {
            if (!IsDialogMessageW(dlg, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
        if (IsWindow(dlg)) DestroyWindow(dlg);
    }
};

} // namespace

AppWindow::AppWindow()
    : solitaire_(std::make_unique<SolitaireGame>()),
      spider_(std::make_unique<SpiderGame>()),
      freecell_(std::make_unique<FreeCellGame>()),
      minesweeper_(std::make_unique<MinesweeperGame>()) {}

AppWindow::~AppWindow() {
    releaseBackBuffer();
    if (uiFont_) DeleteObject(uiFont_);
    if (uiBoldFont_) DeleteObject(uiBoldFont_);
    if (uiLogFont_) DeleteObject(uiLogFont_);
    if (sidebarBgBrush_) DeleteObject(sidebarBgBrush_);
    if (logBgBrush_) DeleteObject(logBgBrush_);
}

IGame* AppWindow::currentGame() {
    switch (activeKind_) {
        case GameKind::Solitaire:   return solitaire_.get();
        case GameKind::Spider:      return spider_.get();
        case GameKind::FreeCell:    return freecell_.get();
        case GameKind::Minesweeper: return minesweeper_.get();
        default:                    return nullptr;
    }
}

const IGame* AppWindow::currentGame() const {
    switch (activeKind_) {
        case GameKind::Solitaire:   return solitaire_.get();
        case GameKind::Spider:      return spider_.get();
        case GameKind::FreeCell:    return freecell_.get();
        case GameKind::Minesweeper: return minesweeper_.get();
        default:                    return nullptr;
    }
}

void AppWindow::refreshDpiFonts() {
    if (hwnd_) {
        UINT dpi = GetDpiForWindow(hwnd_);
        if (dpi > 0) dpiScale_ = static_cast<float>(dpi) / 96.0f;
    }
    if (uiFont_) DeleteObject(uiFont_);
    if (uiBoldFont_) DeleteObject(uiBoldFont_);
    if (uiLogFont_) DeleteObject(uiLogFont_);

    uiFont_ = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    uiBoldFont_ = CreateFontW(-S(14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    uiLogFont_ = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");

    HWND ctrls[] = { btnAiHint_, btnAiStep_, btnAiAutoPlay_, btnAiAnalyze_,
                     btnLocalHint_, btnAiSettings_, btnClearLog_, edtAiInput_, btnAiSend_ };
    for (HWND c : ctrls) {
        if (c) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(uiBoldFont_), TRUE);
    }
    if (edtAiLog_) SendMessageW(edtAiLog_, WM_SETFONT, reinterpret_cast<WPARAM>(uiLogFont_), TRUE);
    if (edtAiInput_) SendMessageW(edtAiInput_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
}

void AppWindow::applyBoardZoom(float newZoom) {
    boardZoom_ = std::clamp(newZoom, 0.75f, 1.45f);
    solitaire_->setZoom(boardZoom_);
    spider_->setZoom(boardZoom_);
    freecell_->setZoom(boardZoom_);
    minesweeper_->setZoom(boardZoom_);
    needsRedraw_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool AppWindow::create(HINSTANCE hInst, int nCmdShow, GameKind initialGame) {
    hInst_ = hInst;
    activeKind_ = initialGame;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = &AppWindow::staticWndProc;
    wc.hInstance = hInst_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"Win7ClassicGamesMainWnd";
    if (!RegisterClassExW(&wc)) return false;

    sidebarBgBrush_ = CreateSolidBrush(RGB(238, 244, 251));
    logBgBrush_ = CreateSolidBrush(RGB(252, 254, 255));

    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    int workW = workArea.right - workArea.left;
    int workH = workArea.bottom - workArea.top;

    // Generous initial window size (~88% of screen work area so cards look big & comfortable immediately!)
    int winW = std::max(1024, static_cast<int>(workW * 0.88));
    int winH = std::max(680, static_cast<int>(workH * 0.88));
    int posX = workArea.left + (workW - winW) / 2;
    int posY = workArea.top + (workH - winH) / 2;

    hwnd_ = CreateWindowExW(
        0,
        wc.lpszClassName,
        L"Windows 7 经典游戏合集 (C++20 原生版 · DeepSeek AI 引擎辅助)",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        posX, posY, winW, winH,
        nullptr, nullptr, hInst_, this);

    if (!hwnd_) return false;

    refreshDpiFonts();
    rebuildMenus();
    createSidebarControls();
    switchGame(initialGame);
    layoutChildren();

    QueryPerformanceFrequency(&qpcFreq_);
    QueryPerformanceCounter(&lastQpc_);
    SetTimer(hwnd_, TIMER_ANIM, 250, nullptr);

    ShowWindow(hwnd_, nCmdShow);
    UpdateWindow(hwnd_);
    return true;
}

bool AppWindow::isFrameAnimating() const {
    if (const auto* g = currentGame()) {
        return g->isAnimating() || autoCompleting_;
    }
    return false;
}

void AppWindow::stepFrame() {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    double elapsed = static_cast<double>(now.QuadPart - lastQpc_.QuadPart) /
                     static_cast<double>(qpcFreq_.QuadPart);
    lastQpc_ = now;
    float dt = static_cast<float>(std::clamp(elapsed, 0.0, 0.05));
    animTime_ += dt;

    if (auto* g = currentGame()) {
        g->onTick(dt);
        if (g->canAutoComplete() && !autoCompleting_) {
            autoCompleting_ = true;
            SetTimer(hwnd_, TIMER_AUTOCOMPLETE, 80, nullptr);
        }
    }
}

int AppWindow::runMessageLoop() {
    timeBeginPeriod(1);
    MSG msg{};
    bool running = true;

    while (running) {
        if (isFrameAnimating() || needsRedraw_) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) {
                    running = false;
                    break;
                }
                if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && msg.hwnd == edtAiInput_) {
                    triggerCustomAiQuestion();
                    continue;
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (!running) break;

            stepFrame();
            needsRedraw_ = false;
            RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);

            if (isFrameAnimating()) {
                if (FAILED(DwmFlush())) {
                    Sleep(8);
                }
            }
        } else {
            BOOL res = GetMessageW(&msg, nullptr, 0, 0);
            if (res <= 0) break;
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && msg.hwnd == edtAiInput_) {
                triggerCustomAiQuestion();
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            QueryPerformanceCounter(&lastQpc_);
        }
    }

    timeEndPeriod(1);
    return static_cast<int>(msg.wParam);
}

void AppWindow::rebuildMenus() {
    if (hMenu_) DestroyMenu(hMenu_);
    hMenu_ = CreateMenu();

    HMENU hGame = CreatePopupMenu();
    AppendMenuW(hGame, MF_STRING, IDM_LOBBY, L"返回游戏大厅(&H)\tEsc");
    AppendMenuW(hGame, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hGame, MF_STRING, IDM_NEW_GAME, L"新游戏(&N)\tF2");
    AppendMenuW(hGame, MF_STRING, IDM_RESTART, L"重开当前牌局/雷局(&R)\tCtrl+R");
    AppendMenuW(hGame, MF_STRING, IDM_UNDO, L"撤销一步(&U)\tCtrl+Z");

    hModeMenu_ = CreatePopupMenu();
    if (auto* g = currentGame()) {
        auto modes = g->modeNames();
        for (size_t i = 0; i < modes.size(); ++i) {
            AppendMenuW(hModeMenu_, MF_STRING, static_cast<UINT_PTR>(IDM_MODE_BASE + i), modes[i].c_str());
        }
    } else {
        AppendMenuW(hModeMenu_, MF_STRING | MF_GRAYED, 0, L"（请先进入游戏）");
    }
    AppendMenuW(hGame, MF_POPUP, reinterpret_cast<UINT_PTR>(hModeMenu_), L"难度与模式(&M)");

    if (activeKind_ == GameKind::Solitaire) {
        AppendMenuW(hGame, MF_STRING, IDM_AUTOCOMPLETE, L"自动收牌完成(&C)");
    } else if (activeKind_ == GameKind::FreeCell) {
        AppendMenuW(hGame, MF_STRING, IDM_FREECELL_DEAL, L"选择牌局编号 (#1~#1000000)...(&D)");
    } else if (activeKind_ == GameKind::Minesweeper) {
        AppendMenuW(hGame, MF_STRING, IDM_MINE_CUSTOM, L"自定义雷区大小...(&C)");
    }

    AppendMenuW(hGame, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hGame, MF_STRING, IDM_EXIT, L"退出(&X)\tAlt+F4");
    AppendMenuW(hMenu_, MF_POPUP, reinterpret_cast<UINT_PTR>(hGame), L"游戏(&G)");

    HMENU hSwitch = CreatePopupMenu();
    AppendMenuW(hSwitch, MF_STRING | (activeKind_ == GameKind::Solitaire ? MF_CHECKED : 0), IDM_GAME_SOLITAIRE, L"纸牌 (Klondike)\t1");
    AppendMenuW(hSwitch, MF_STRING | (activeKind_ == GameKind::Spider ? MF_CHECKED : 0), IDM_GAME_SPIDER, L"蜘蛛纸牌 (Spider)\t2");
    AppendMenuW(hSwitch, MF_STRING | (activeKind_ == GameKind::FreeCell ? MF_CHECKED : 0), IDM_GAME_FREECELL, L"空当接龙 (FreeCell)\t3");
    AppendMenuW(hSwitch, MF_STRING | (activeKind_ == GameKind::Minesweeper ? MF_CHECKED : 0), IDM_GAME_MINESWEEPER, L"扫雷 (Minesweeper)\t4");
    AppendMenuW(hMenu_, MF_POPUP, reinterpret_cast<UINT_PTR>(hSwitch), L"切换游戏(&S)");

    HMENU hView = CreatePopupMenu();
    AppendMenuW(hView, MF_STRING, IDM_VIEW_ZOOM_IN, L"放大牌面/棋盘\tCtrl++");
    AppendMenuW(hView, MF_STRING, IDM_VIEW_ZOOM_OUT, L"缩小牌面/棋盘\tCtrl+-");
    AppendMenuW(hView, MF_STRING, IDM_VIEW_ZOOM_RESET, L"重置自适应铺满 (100%)\tCtrl+0");
    AppendMenuW(hView, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hView, MF_STRING | (sidebarVisible_ ? MF_CHECKED : 0), IDM_TOGGLE_SIDEBAR, L"显示右侧 AI 辅助栏\tF4");
    AppendMenuW(hMenu_, MF_POPUP, reinterpret_cast<UINT_PTR>(hView), L"视图与缩放(&V)");

    HMENU hAi = CreatePopupMenu();
    AppendMenuW(hAi, MF_STRING, IDM_AI_HINT, L"DeepSeek AI 智能提示（含底层工具求解）\tF1");
    AppendMenuW(hAi, MF_STRING, IDM_AI_STEP, L"DeepSeek AI 自动走一步\tF3");
    AppendMenuW(hAi, MF_STRING | (aiAutoPlaying_ ? MF_CHECKED : 0), IDM_AI_AUTOPLAY, L"AI 自动托管代打 (开关)\tF5");
    AppendMenuW(hAi, MF_STRING, IDM_AI_ANALYZE, L"DeepSeek AI 深度局势评估");
    AppendMenuW(hAi, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hAi, MF_STRING, IDM_LOCAL_HINT, L"本地 C++ 深度求解器提示\tH");
    AppendMenuW(hAi, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hAi, MF_STRING, IDM_AI_SETTINGS, L"DeepSeek API 设置 (deepseek-flash-1017)...");
    AppendMenuW(hMenu_, MF_POPUP, reinterpret_cast<UINT_PTR>(hAi), L"AI 辅助(&A)");

    HMENU hHelp = CreatePopupMenu();
    AppendMenuW(hHelp, MF_STRING, IDM_HELP_RULES, L"操作与快捷键说明");
    AppendMenuW(hHelp, MF_STRING, IDM_HELP_ABOUT, L"关于 Windows 7 经典游戏合集");
    AppendMenuW(hMenu_, MF_POPUP, reinterpret_cast<UINT_PTR>(hHelp), L"帮助(&H)");

    SetMenu(hwnd_, hMenu_);
    updateModeMenuChecks();
    DrawMenuBar(hwnd_);
}

void AppWindow::updateModeMenuChecks() {
    auto* g = currentGame();
    if (!g || !hModeMenu_) return;
    int cur = g->currentMode();
    auto modes = g->modeNames();
    for (size_t i = 0; i < modes.size(); ++i) {
        CheckMenuItem(hModeMenu_, static_cast<UINT>(IDM_MODE_BASE + i),
                      MF_BYCOMMAND | (static_cast<int>(i) == cur ? MF_CHECKED : MF_UNCHECKED));
    }
}

void AppWindow::createSidebarControls() {
    auto mkBtn = [&](const wchar_t* text, WORD id) {
        HWND h = CreateWindowExW(0, L"BUTTON", text,
                                 WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                 0, 0, 10, 10, hwnd_, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), hInst_, nullptr);
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(uiBoldFont_), TRUE);
        return h;
    };

    btnAiHint_ = mkBtn(L"AI 智能提示 (F1)", IDC_BTN_AI_HINT);
    btnAiStep_ = mkBtn(L"AI 走一步 (F3)", IDC_BTN_AI_STEP);
    btnAiAutoPlay_ = mkBtn(L"AI 自动代打: 关", IDC_BTN_AI_AUTOPLAY);
    btnAiAnalyze_ = mkBtn(L"深度局势分析", IDC_BTN_AI_ANALYZE);
    btnLocalHint_ = mkBtn(L"本地求解 (H)", IDC_BTN_LOCAL_HINT);
    btnAiSettings_ = mkBtn(L"API 设置", IDC_BTN_AI_SETTINGS);
    btnClearLog_ = mkBtn(L"清空", IDC_BTN_CLEAR_LOG);

    edtAiLog_ = CreateWindowExW(0, L"EDIT", L"",
                                WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL,
                                0, 0, 10, 10, hwnd_, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_EDT_AI_LOG)), hInst_, nullptr);
    SendMessageW(edtAiLog_, WM_SETFONT, reinterpret_cast<WPARAM>(uiLogFont_), TRUE);
    SendMessageW(edtAiLog_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(10), S(10)));

    edtAiInput_ = CreateWindowExW(0, L"EDIT", L"",
                                  WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                                  0, 0, 10, 10, hwnd_, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_EDT_AI_INPUT)), hInst_, nullptr);
    SendMessageW(edtAiInput_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
    SendMessageW(edtAiInput_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(8), S(8)));
    SendMessageW(edtAiInput_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"向 DeepSeek 提问当前局势..."));

    btnAiSend_ = mkBtn(L"发送", IDC_BTN_AI_SEND);

    setAiLog(L"就绪：按 F1 智能提示，F3 走一步，F5 自动代打，H 本地秒解。\n快捷键 Ctrl++ / Ctrl+- 可缩放牌面。");
    updateSidebarStatus();
}

void AppWindow::layoutChildren() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    int sbW = S(sidebarWidthDip_);
    int statusH = S(statusBarHeightDip_);
    bool showSb = sidebarVisible_ && (w > sbW + S(320));
    int showCmd = showSb ? SW_SHOW : SW_HIDE;

    HWND ctrls[] = { btnAiHint_, btnAiStep_, btnAiAutoPlay_, btnAiAnalyze_,
                     btnLocalHint_, btnAiSettings_, btnClearLog_, edtAiLog_, edtAiInput_, btnAiSend_ };
    for (HWND c : ctrls) {
        if (c) ShowWindow(c, showCmd);
    }

    if (showSb) {
        int pad = S(14);
        int gap = S(8);
        int sx = w - sbW + pad;
        int sw = sbW - pad * 2;
        int y = S(headerCardHeightDip_) + S(22);

        int btnH = S(36);
        int smallH = S(32);
        int halfW = (sw - gap) / 2;

        // Row 1: Primary AI actions
        MoveWindow(btnAiHint_, sx, y, halfW, btnH, TRUE);
        MoveWindow(btnAiStep_, sx + halfW + gap, y, sw - halfW - gap, btnH, TRUE);
        y += btnH + gap;

        // Row 2: Auto-Play & Deep Analysis
        MoveWindow(btnAiAutoPlay_, sx, y, halfW, smallH, TRUE);
        MoveWindow(btnAiAnalyze_, sx + halfW + gap, y, sw - halfW - gap, smallH, TRUE);
        y += smallH + gap;

        // Row 3: Local Solver | API Settings | Clear
        int clearW = S(58);
        int restW = sw - clearW - gap * 2;
        int w1 = restW / 2;
        int w2 = restW - w1;
        MoveWindow(btnLocalHint_, sx, y, w1, smallH, TRUE);
        MoveWindow(btnAiSettings_, sx + w1 + gap, y, w2, smallH, TRUE);
        MoveWindow(btnClearLog_, sx + w1 + w2 + gap * 2, y, clearW, smallH, TRUE);
        y += smallH + S(12);

        int inputH = S(34);
        int bottomPad = statusH + S(12);
        int logH = std::max(S(110), h - y - inputH - bottomPad - gap);
        MoveWindow(edtAiLog_, sx, y, sw, logH, TRUE);
        y += logH + gap;

        int sendW = S(66);
        MoveWindow(edtAiInput_, sx, y, sw - sendW - gap, inputH, TRUE);
        MoveWindow(btnAiSend_, sx + sw - sendW, y, sendW, inputH, TRUE);
    }

    needsRedraw_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::updateSidebarStatus() {
    if (btnAiHint_) EnableWindow(btnAiHint_, !aiBusy_);
    if (btnAiStep_) EnableWindow(btnAiStep_, !aiBusy_);
    if (btnAiAnalyze_) EnableWindow(btnAiAnalyze_, !aiBusy_);
    if (btnAiSend_) EnableWindow(btnAiSend_, !aiBusy_);
    if (btnAiAutoPlay_) {
        SetWindowTextW(btnAiAutoPlay_, aiAutoPlaying_ ? L"停止自动代打" : L"AI 自动代打: 关");
        InvalidateRect(btnAiAutoPlay_, nullptr, TRUE);
    }
    CheckMenuItem(hMenu_, IDM_AI_AUTOPLAY, MF_BYCOMMAND | (aiAutoPlaying_ ? MF_CHECKED : MF_UNCHECKED));
    needsRedraw_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::setAiLog(const std::wstring& text) {
    logHistory_.clear();
    if (!text.empty()) logHistory_.push_back(text);
    if (!edtAiLog_) return;
    std::wstring norm = normalizeNewlinesForEdit(text);
    SetWindowTextW(edtAiLog_, norm.c_str());
    int len = GetWindowTextLengthW(edtAiLog_);
    SendMessageW(edtAiLog_, EM_SETSEL, len, len);
    SendMessageW(edtAiLog_, EM_SCROLLCARET, 0, 0);
}

void AppWindow::appendAiLog(const std::wstring& block) {
    if (!edtAiLog_ || block.empty()) return;
    if (!logHistory_.empty() && logHistory_.back() == block) return;

    logHistory_.push_back(block);
    // Keep only the latest 10 concise entries so the sidebar stays crisp and scannable
    if (logHistory_.size() > 10) {
        logHistory_.erase(logHistory_.begin());
    }

    std::wstring full;
    for (size_t i = 0; i < logHistory_.size(); ++i) {
        if (i > 0) full += L"\r\n\r\n";
        full += normalizeNewlinesForEdit(logHistory_[i]);
    }
    SetWindowTextW(edtAiLog_, full.c_str());
    int len = GetWindowTextLengthW(edtAiLog_);
    SendMessageW(edtAiLog_, EM_SETSEL, len, len);
    SendMessageW(edtAiLog_, EM_SCROLLCARET, 0, 0);
}

void AppWindow::stopAiAutoPlay(const std::wstring& reason) {
    if (!aiAutoPlaying_) return;
    aiAutoPlaying_ = false;
    autoPlayStepCounter_ = 0;
    KillTimer(hwnd_, TIMER_AI_AUTOPLAY);
    updateSidebarStatus();
    if (!reason.empty()) appendAiLog(L"⏹ 自动代打停止：" + reason);
}

void AppWindow::switchGame(GameKind kind) {
    stopAiAutoPlay();
    activeKind_ = kind;
    pendingActionCode_.clear();
    autoCompleting_ = false;
    KillTimer(hwnd_, TIMER_AUTOCOMPLETE);

    std::wstring title = L"Windows 7 经典游戏合集";
    if (auto* g = currentGame()) {
        g->clearVisualHint();
        g->setZoom(boardZoom_);
        title = g->displayName() + L" - Windows 7 经典游戏 (DeepSeek AI)";
    }
    SetWindowTextW(hwnd_, title.c_str());
    rebuildMenus();
    needsRedraw_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::triggerLocalHint() {
    auto* g = currentGame();
    if (!g) {
        appendAiLog(L"请先进入一款游戏。");
        return;
    }
    auto hint = g->computeLocalHint();
    if (hint.valid) {
        g->setVisualHint(hint.visual);
        pendingActionCode_ = hint.actionCode;
        appendAiLog(L"▶ " + hint.summary + L"\n  （本地求解 · 按 F3 执行）");
    } else {
        g->clearVisualHint();
        pendingActionCode_.clear();
        appendAiLog(L"💡 " + hint.summary);
    }
    needsRedraw_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::triggerDeepSeekRequest(const std::string& modePrompt, bool autoExecute, bool analysisOnly) {
    auto* g = currentGame();
    if (!g) {
        appendAiLog(L"请先选择一款游戏。");
        return;
    }
    if (g->isWon() || g->isLost()) {
        stopAiAutoPlay(g->isWon() ? L"本局已胜利！" : L"本局结束");
        return;
    }
    if (!aiClient_.hasApiKey()) {
        if (autoExecute) {
            auto hint = g->computeLocalHint();
            if (hint.valid && g->executeActionCode(hint.actionCode)) {
                appendAiLog(L"▶ " + hint.summary);
                needsRedraw_ = true;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            stopAiAutoPlay(L"暂无更优走法");
            return;
        }
        triggerLocalHint();
        return;
    }
    if (aiBusy_) return;

    aiBusy_ = true;
    updateSidebarStatus();

    auto session = g->createAIToolSession();
    uint64_t seq = ++aiRequestSeq_;
    HWND targetHwnd = hwnd_;

    std::thread([this, targetHwnd, seq, autoExecute, analysisOnly, session, modePrompt]() {
        // Pre-compute C++20 deep solver + legal moves + engine rules locally in ~2ms (ZERO network RTT waste!)
        std::string solverJson = session->runDeepSolverJson(5000);
        std::string rulesJson = session->executeTool("inspect_engine_code", "{}");
        std::string boardJson = session->executeTool("get_board_state", "{}");

        // Build compact top-12 legal move list for ultra-fast token processing
        std::ostringstream movesBrief;
        const auto& lm = session->legalMoves();
        size_t lim = std::min<size_t>(lm.size(), 12);
        for (size_t i = 0; i < lim; ++i) {
            movesBrief << i << ": " << wideToUtf8(lm[i].summary) << "\n";
        }

        auto* payload = new AIAsyncPayload();
        payload->seq = seq;
        payload->autoExecute = autoExecute;
        payload->session = session;

        if (!analysisOnly) {
            // FAST 1-RTT MODE (~0.5~1.0s!): Pre-injected C++20 solver + Keep-Alive TLS + tiny crisp output!
            std::string sysPrompt =
                "你是极简高效的 Windows 7 经典游戏 AI。底层 C++20 求解器已完成搜索核验。\n"
                "严格按以下两行格式回复，绝不废话：\n"
                "MOVE_ID: <选中的合法数字编号>\n"
                "<用1句不超过20字的精炼中文说明核心目的，禁止出现任何代码/编号/客套话>";

            std::string userPrompt =
                "底层规则摘要: " + rulesJson + "\n"
                "C++深度求解器结果: " + solverJson + "\n"
                "候选合法走法:\n" + movesBrief.str() +
                "任务: " + modePrompt;

            payload->response = aiClient_.askSync(sysPrompt, userPrompt, 95);
        } else {
            // DEEP ANALYSIS / CUSTOM Q&A: interactive Tool Calling (simulate_moves) with concise <=65-char output!
            std::string sysPrompt =
                "你是精简干练的 Windows 7 游戏策略大师，可直接调用底层引擎工具验证分支。\n"
                "回复要求：抓重点、极其精炼（总字数≤65字，最多3条短句），不要讲废话，不要输出技术编号。\n"
                "若给出推荐步，在末尾加一行 `MOVE_ID: <数字>`。";

            std::string userPrompt =
                "盘面: " + boardJson + "\n"
                "C++求解器推荐: " + solverJson + "\n"
                "候选走法:\n" + movesBrief.str() +
                "问题: " + modePrompt;

            auto tools = AIToolSession::toolDefinitions();
            auto executor = [session](const std::string& name, const std::string& args) {
                return session->executeTool(name, args);
            };
            payload->response = aiClient_.askWithToolsSync(sysPrompt, userPrompt, tools, executor, 3, 240);
        }

        if (!PostMessageW(targetHwnd, WM_APP_AI_RESULT, 0, reinterpret_cast<LPARAM>(payload))) {
            delete payload;
        }
    }).detach();
}

void AppWindow::triggerCustomAiQuestion() {
    if (!edtAiInput_) return;
    wchar_t buf[512]{};
    GetWindowTextW(edtAiInput_, buf, static_cast<int>(std::size(buf)));
    std::wstring q(buf);
    if (q.empty()) return;
    SetWindowTextW(edtAiInput_, L"");
    appendAiLog(L"问：" + q);
    triggerDeepSeekRequest(wideToUtf8(q), false, true);
}

void AppWindow::executePendingOrAskAi() {
    auto* g = currentGame();
    if (!g) return;
    if (!pendingActionCode_.empty()) {
        std::string code = pendingActionCode_;
        pendingActionCode_.clear();
        auto resolved = g->resolveActionCode(code);
        if (g->executeActionCode(code)) {
            g->clearVisualHint();
            std::wstring desc = (resolved && resolved->valid) ? resolved->summary : L"已执行推荐步";
            appendAiLog(L"▶ " + desc);
            needsRedraw_ = true;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }
    triggerDeepSeekRequest("选最优一步并一句话说理由。", true, false);
}

void AppWindow::onAiResult(AIAsyncPayload* payload) {
    if (!payload) return;
    std::unique_ptr<AIAsyncPayload> holder(payload);

    if (payload->seq != aiRequestSeq_.load()) return;

    aiBusy_ = false;
    updateSidebarStatus();

    const auto& r = payload->response;
    if (!r.ok) {
        stopAiAutoPlay(L"网络出错");
        appendAiLog(L"⚠ " + utf8ToWide(r.errorMessage));
        return;
    }

    auto* g = currentGame();
    std::optional<SuggestedAction> chosenAction;

    if (payload->session && r.committedMoveId >= 0 &&
        r.committedMoveId < static_cast<int>(payload->session->legalMoves().size())) {
        chosenAction = payload->session->legalMoves()[r.committedMoveId];
    }
    if (!chosenAction && g && !r.actionCode.empty()) {
        chosenAction = g->resolveActionCode(r.actionCode);
    }
    if (!chosenAction && payload->session) {
        int smid = payload->session->bestSolverMoveId();
        if (smid >= 0 && smid < static_cast<int>(payload->session->legalMoves().size())) {
            chosenAction = payload->session->legalMoves()[smid];
        }
    }

    // Ultra-clean 2-line human-readable display (ZERO tool trace spam!)
    std::wostringstream msg;
    if (chosenAction && chosenAction->valid) {
        msg << L"▶ " << chosenAction->summary;
        if (!r.content.empty()) msg << L"\n  " << utf8ToWide(r.content);
    } else if (!r.content.empty()) {
        msg << utf8ToWide(r.content);
    }
    appendAiLog(msg.str());

    if (g && chosenAction && chosenAction->valid) {
        pendingActionCode_ = chosenAction->actionCode;
        if (payload->autoExecute) {
            if (g->executeActionCode(chosenAction->actionCode)) {
                pendingActionCode_.clear();
                g->clearVisualHint();
                if (g->isWon()) {
                    stopAiAutoPlay(L"🎉 已通关胜利！");
                } else if (g->isLost()) {
                    stopAiAutoPlay(L"踩雷结束");
                }
            } else {
                g->setVisualHint(chosenAction->visual);
                stopAiAutoPlay(L"无法执行该步");
            }
        } else {
            g->setVisualHint(chosenAction->visual);
        }
        needsRedraw_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else if (payload->autoExecute) {
        stopAiAutoPlay(L"暂无合法步");
    }
}

void AppWindow::drawModernButton(DRAWITEMSTRUCT* dis) {
    if (!dis) return;
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    WORD id = static_cast<WORD>(dis->CtlID);

    using namespace Gdiplus;
    Graphics g(hdc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

    // Paint background matching sidebar
    SolidBrush parentBg(Color(255, 238, 244, 251));
    g.FillRectangle(&parentBg, 0, 0, w, h);

    Color topC(255, 255, 255, 255), botC(255, 234, 241, 249), borderC(255, 168, 188, 214), textC(255, 24, 48, 82);

    if (id == IDC_BTN_AI_HINT || id == IDC_BTN_AI_SEND) {
        topC = pressed ? Color(255, 22, 92, 184) : Color(255, 38, 122, 226);
        botC = pressed ? Color(255, 16, 72, 152) : Color(255, 24, 96, 192);
        borderC = Color(255, 18, 76, 158);
        textC = Color(255, 255, 255, 255);
    } else if (id == IDC_BTN_AI_STEP) {
        topC = pressed ? Color(255, 22, 134, 78) : Color(255, 34, 166, 98);
        botC = pressed ? Color(255, 16, 108, 62) : Color(255, 24, 136, 78);
        borderC = Color(255, 18, 114, 66);
        textC = Color(255, 255, 255, 255);
    } else if (id == IDC_BTN_AI_AUTOPLAY && aiAutoPlaying_) {
        topC = pressed ? Color(255, 190, 52, 52) : Color(255, 226, 68, 68);
        botC = pressed ? Color(255, 156, 36, 36) : Color(255, 192, 46, 46);
        borderC = Color(255, 156, 34, 34);
        textC = Color(255, 255, 255, 255);
    } else if (pressed) {
        topC = Color(255, 214, 228, 245);
        botC = Color(255, 198, 216, 238);
    }

    if (disabled) {
        topC = Color(255, 220, 226, 234);
        botC = Color(255, 210, 216, 225);
        borderC = Color(255, 186, 194, 206);
        textC = Color(255, 130, 140, 156);
    }

    float r = SF(7.0f);
    GraphicsPath p;
    render::addRoundedRectPath(p, 1.0f, 1.0f, static_cast<float>(w) - 2.5f, static_cast<float>(h) - 2.5f, r);
    LinearGradientBrush bg(PointF(0, 0), PointF(0, static_cast<float>(h)), topC, botC);
    g.FillPath(&bg, &p);
    Pen pen(borderC, 1.2f);
    g.DrawPath(&pen, &p);

    wchar_t label[128]{};
    GetWindowTextW(dis->hwndItem, label, static_cast<int>(std::size(label)));
    FontFamily ff(L"Microsoft YaHei UI");
    Font f(&ff, SF(13.5f), (id == IDC_BTN_AI_HINT || id == IDC_BTN_AI_STEP) ? FontStyleBold : FontStyleRegular, UnitPixel);
    StringFormat sf;
    sf.SetAlignment(StringAlignmentCenter);
    sf.SetLineAlignment(StringAlignmentCenter);
    SolidBrush tb(textC);
    float yOff = pressed ? 1.0f : 0.0f;
    g.DrawString(label, -1, &f, Gdiplus::RectF(0.0f, yOff, static_cast<float>(w), static_cast<float>(h)), &sf, &tb);
}

void AppWindow::renderSidebarChrome(Gdiplus::Graphics& g, float x, float y, float w, float h) {
    using namespace Gdiplus;
    SolidBrush sbBg(Color(255, 238, 244, 251));
    g.FillRectangle(&sbBg, x, y, w, h);
    Pen sep(Color(255, 174, 194, 220), 1.0f);
    g.DrawLine(&sep, x, y, x, y + h);

    // Modern Aero Sapphire Header Card (zero text clipping at any DPI!)
    float pad = SF(14.0f);
    float cardX = x + pad;
    float cardY = y + SF(12.0f);
    float cardW = w - pad * 2.0f;
    float cardH = SF(static_cast<float>(headerCardHeightDip_));

    GraphicsPath p;
    render::addRoundedRectPath(p, cardX, cardY, cardW, cardH, SF(11.0f));
    LinearGradientBrush hdr(PointF(cardX, cardY), PointF(cardX + cardW, cardY + cardH),
                            Color(255, 20, 68, 134), Color(255, 13, 42, 88));
    g.FillPath(&hdr, &p);
    Pen hdrBorder(Color(190, 96, 172, 248), 1.2f);
    g.DrawPath(&hdrBorder, &p);

    FontFamily ff(L"Microsoft YaHei UI");
    Font titleF(&ff, SF(16.0f), FontStyleBold, UnitPixel);
    Font subF(&ff, SF(12.0f), FontStyleRegular, UnitPixel);
    Font pillF(&ff, SF(11.5f), FontStyleBold, UnitPixel);
    StringFormat leftFmt;
    leftFmt.SetAlignment(StringAlignmentNear);
    leftFmt.SetLineAlignment(StringAlignmentCenter);

    SolidBrush whiteB(Color(255, 248, 252, 255));
    SolidBrush subB(Color(215, 186, 220, 252));

    float tx = cardX + SF(14.0f);
    g.DrawString(L"DeepSeek AI 领航助手", -1, &titleF,
                 Gdiplus::RectF(tx, cardY + SF(8.0f), cardW - SF(28.0f), SF(24.0f)), &leftFmt, &whiteB);

    AIConfig cfg = aiClient_.config();
    std::wstring modelLine = L"模型: " + utf8ToWide(cfg.model) + L" · 引擎工具已直连";
    g.DrawString(modelLine.c_str(), -1, &subF,
                 Gdiplus::RectF(tx, cardY + SF(34.0f), cardW - SF(28.0f), SF(20.0f)), &leftFmt, &subB);

    // Live status pill badge
    std::wstring pillText;
    Color pillBg;
    if (aiBusy_) {
        pillText = L"● 正在调用工具与深度推理...";
        pillBg = Color(255, 214, 138, 24);
    } else if (aiAutoPlaying_) {
        pillText = L"● AI 自动代打运行中";
        pillBg = Color(255, 34, 158, 92);
    } else if (aiClient_.hasApiKey()) {
        pillText = L"● API Key 已就绪";
        pillBg = Color(255, 32, 150, 88);
    } else {
        pillText = L"● 未配置 Key（可用本地求解器）";
        pillBg = Color(255, 110, 128, 154);
    }

    float pillY = cardY + SF(58.0f);
    float pillH = SF(22.0f);
    float pillW = std::min(cardW - SF(28.0f), SF(230.0f));
    GraphicsPath pillP;
    render::addRoundedRectPath(pillP, tx, pillY, pillW, pillH, pillH * 0.5f);
    SolidBrush pillBrush(pillBg);
    g.FillPath(&pillBrush, &pillP);

    StringFormat centerFmt;
    centerFmt.SetAlignment(StringAlignmentCenter);
    centerFmt.SetLineAlignment(StringAlignmentCenter);
    g.DrawString(pillText.c_str(), -1, &pillF, Gdiplus::RectF(tx, pillY, pillW, pillH), &centerFmt, &whiteB);
}

void AppWindow::showApiSettingsDialog() {
    struct Ctx {
        ModalDialogLoop loop;
        AppWindow* app = nullptr;
        HWND edtKey = nullptr;
        HWND edtUrl = nullptr;
        HWND cmbModel = nullptr;
        HWND chkShowKey = nullptr;
        HWND chkThinking = nullptr;
        HWND lblTest = nullptr;
        HWND btnTest = nullptr;
    } ctx;
    ctx.loop.owner = hwnd_;
    ctx.app = this;

    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
            auto* c = reinterpret_cast<Ctx*>(GetWindowLongPtrW(h, GWLP_USERDATA));
            if (m == WM_NCCREATE) {
                auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
                SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
                return TRUE;
            }
            if (!c) return DefWindowProcW(h, m, w, l);
            switch (m) {
                case WM_CLOSE:
                    c->loop.done = true;
                    return 0;
                case WM_COMMAND: {
                    WORD id = LOWORD(w);
                    if (id == 101) {
                        BOOL show = (SendMessageW(c->chkShowKey, BM_GETCHECK, 0, 0) == BST_CHECKED);
                        SendMessageW(c->edtKey, EM_SETPASSWORDCHAR, show ? 0 : L'●', 0);
                        InvalidateRect(c->edtKey, nullptr, TRUE);
                    } else if (id == 102) {
                        wchar_t kBuf[512]{}, uBuf[512]{}, mBuf[256]{};
                        GetWindowTextW(c->edtKey, kBuf, 512);
                        GetWindowTextW(c->edtUrl, uBuf, 512);
                        GetWindowTextW(c->cmbModel, mBuf, 256);
                        AIConfig tmp;
                        tmp.apiKey = wideToUtf8(kBuf);
                        tmp.baseUrl = wideToUtf8(uBuf);
                        tmp.model = wideToUtf8(mBuf);
                        tmp.enableThinking = (SendMessageW(c->chkThinking, BM_GETCHECK, 0, 0) == BST_CHECKED);

                        DeepSeekClient tester;
                        tester.setConfig(tmp);
                        SetWindowTextW(c->lblTest, L"正在测试连接 DeepSeek API...");
                        UpdateWindow(c->lblTest);
                        auto resp = tester.askSync("你是测试助手。", "请仅回复：连接成功", 32);
                        if (resp.ok) {
                            std::wstring okMsg = L"连接成功！实际响应模型: " + utf8ToWide(resp.effectiveModel);
                            SetWindowTextW(c->lblTest, okMsg.c_str());
                        } else {
                            SetWindowTextW(c->lblTest, (L"失败: " + utf8ToWide(resp.errorMessage)).c_str());
                        }
                    } else if (id == IDOK) {
                        wchar_t kBuf[512]{}, uBuf[512]{}, mBuf[256]{};
                        GetWindowTextW(c->edtKey, kBuf, 512);
                        GetWindowTextW(c->edtUrl, uBuf, 512);
                        GetWindowTextW(c->cmbModel, mBuf, 256);
                        AIConfig cfg;
                        cfg.apiKey = wideToUtf8(kBuf);
                        cfg.baseUrl = wideToUtf8(uBuf);
                        cfg.model = wideToUtf8(mBuf);
                        cfg.enableThinking = (SendMessageW(c->chkThinking, BM_GETCHECK, 0, 0) == BST_CHECKED);
                        c->app->aiClient_.setConfig(cfg);
                        c->loop.accepted = true;
                        c->loop.done = true;
                    } else if (id == IDCANCEL) {
                        c->loop.done = true;
                    }
                    return 0;
                }
            }
            return DefWindowProcW(h, m, w, l);
        };
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"Win7AiSettingsDlg";
        RegisterClassExW(&wc);
        reg = true;
    }

    RECT pr{};
    GetWindowRect(hwnd_, &pr);
    int dw = S(520), dh = S(360);
    int dx = pr.left + (pr.right - pr.left - dw) / 2;
    int dy = pr.top + (pr.bottom - pr.top - dh) / 2;

    ctx.loop.dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, L"Win7AiSettingsDlg",
        L"DeepSeek AI API 设置 (deepseek-flash-1017)",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        dx, dy, dw, dh, hwnd_, nullptr, hInst_, &ctx);

    auto mk = [&](const wchar_t* cls, const wchar_t* txt, DWORD st, DWORD ex, int x, int y, int w, int h, WORD id = 0) {
        HWND cw = CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | st,
                                  S(x), S(y), S(w), S(h), ctx.loop.dlg, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), hInst_, nullptr);
        SendMessageW(cw, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        return cw;
    };

    AIConfig cur = aiClient_.config();

    mk(L"STATIC", L"API Key (保存在本地 ai_config.ini):", SS_LEFT, 0, 18, 16, 460, 22);
    ctx.edtKey = mk(L"EDIT", utf8ToWide(cur.apiKey).c_str(), ES_AUTOHSCROLL | ES_PASSWORD | WS_TABSTOP, WS_EX_CLIENTEDGE, 18, 40, 385, 28);
    SendMessageW(ctx.edtKey, EM_SETPASSWORDCHAR, L'●', 0);
    ctx.chkShowKey = mk(L"BUTTON", L"显示", BS_AUTOCHECKBOX | WS_TABSTOP, 0, 412, 42, 78, 24, 101);

    mk(L"STATIC", L"API Base URL (OpenAI 兼容接口):", SS_LEFT, 0, 18, 78, 460, 22);
    ctx.edtUrl = mk(L"EDIT", utf8ToWide(cur.baseUrl).c_str(), ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 18, 102, 468, 28);

    mk(L"STATIC", L"模型名称 (默认 deepseek-flash-1017，官方站自动兼容 deepseek-flash):", SS_LEFT, 0, 18, 140, 470, 22);
    ctx.cmbModel = mk(L"COMBOBOX", L"", CBS_DROPDOWN | WS_VSCROLL | WS_TABSTOP, 0, 18, 164, 468, 150);
    const wchar_t* presets[] = { L"deepseek-flash-1017", L"deepseek-flash", L"deepseek-v4-flash", L"deepseek-chat", L"deepseek-reasoner" };
    for (const auto* p : presets) SendMessageW(ctx.cmbModel, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(p));
    SetWindowTextW(ctx.cmbModel, utf8ToWide(cur.model).c_str());

    ctx.chkThinking = mk(L"BUTTON", L"启用深度思考模式 (Thinking，关闭则响应更快)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, 18, 204, 460, 26);
    if (cur.enableThinking) SendMessageW(ctx.chkThinking, BM_SETCHECK, BST_CHECKED, 0);

    ctx.lblTest = mk(L"STATIC", L"提示: 支持 DeepSeek 官方接口与任意 OpenAI 兼容中转站。", SS_LEFT, 0, 18, 238, 468, 36);

    ctx.btnTest = mk(L"BUTTON", L"测试连接", BS_PUSHBUTTON | WS_TABSTOP, 0, 18, 282, 110, 34, 102);
    mk(L"BUTTON", L"保存设置", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 286, 282, 95, 34, IDOK);
    mk(L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 0, 391, 282, 95, 34, IDCANCEL);

    ctx.loop.run();
    if (ctx.loop.accepted) {
        updateSidebarStatus();
        appendAiLog(L"✅ 已保存 DeepSeek 配置：" + utf8ToWide(aiClient_.config().model));
    }
}

void AppWindow::showFreeCellDealDialog() {
    struct Ctx {
        ModalDialogLoop loop;
        HWND edtNum = nullptr;
        int result = -1;
    } ctx;
    ctx.loop.owner = hwnd_;

    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
            auto* c = reinterpret_cast<Ctx*>(GetWindowLongPtrW(h, GWLP_USERDATA));
            if (m == WM_NCCREATE) {
                SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
                return TRUE;
            }
            if (!c) return DefWindowProcW(h, m, w, l);
            if (m == WM_CLOSE) { c->loop.done = true; return 0; }
            if (m == WM_COMMAND) {
                if (LOWORD(w) == IDOK) {
                    wchar_t buf[64]{};
                    GetWindowTextW(c->edtNum, buf, 64);
                    try { c->result = std::stoi(buf); } catch (...) { c->result = 1; }
                    c->loop.accepted = true;
                    c->loop.done = true;
                } else if (LOWORD(w) == IDCANCEL) {
                    c->loop.done = true;
                }
                return 0;
            }
            return DefWindowProcW(h, m, w, l);
        };
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"Win7FreeCellDealDlg";
        RegisterClassExW(&wc);
        reg = true;
    }

    RECT pr{}; GetWindowRect(hwnd_, &pr);
    int dw = S(350), dh = S(175);
    ctx.loop.dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, L"Win7FreeCellDealDlg", L"选择空当接龙牌局编号",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        pr.left + (pr.right - pr.left - dw) / 2, pr.top + (pr.bottom - pr.top - dh) / 2,
        dw, dh, hwnd_, nullptr, hInst_, &ctx);

    auto mk = [&](const wchar_t* cls, const wchar_t* txt, DWORD st, DWORD ex, int x, int y, int w, int h, WORD id = 0) {
        HWND cw = CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | st,
                                  S(x), S(y), S(w), S(h), ctx.loop.dlg, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), hInst_, nullptr);
        SendMessageW(cw, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        return cw;
    };

    mk(L"STATIC", L"输入微软经典空当接龙局号 (1 ~ 1000000):", SS_LEFT, 0, 18, 18, 305, 22);
    ctx.edtNum = mk(L"EDIT", std::to_wstring(freecell_->dealNumber()).c_str(), ES_NUMBER | WS_TABSTOP, WS_EX_CLIENTEDGE, 18, 46, 300, 28);
    mk(L"BUTTON", L"开局", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 130, 92, 88, 32, IDOK);
    mk(L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 0, 228, 92, 88, 32, IDCANCEL);

    ctx.loop.run();
    if (ctx.loop.accepted && ctx.result >= 1) {
        freecell_->newGameWithSeed(ctx.result);
        needsRedraw_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void AppWindow::showMinesweeperCustomDialog() {
    struct Ctx {
        ModalDialogLoop loop;
        HWND edtR = nullptr, edtC = nullptr, edtM = nullptr;
        int r = 16, c = 16, m = 40;
    } ctx;
    ctx.loop.owner = hwnd_;

    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
            auto* c = reinterpret_cast<Ctx*>(GetWindowLongPtrW(h, GWLP_USERDATA));
            if (m == WM_NCCREATE) {
                SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
                return TRUE;
            }
            if (!c) return DefWindowProcW(h, m, w, l);
            if (m == WM_CLOSE) { c->loop.done = true; return 0; }
            if (m == WM_COMMAND) {
                if (LOWORD(w) == IDOK) {
                    wchar_t b1[32]{}, b2[32]{}, b3[32]{};
                    GetWindowTextW(c->edtR, b1, 32);
                    GetWindowTextW(c->edtC, b2, 32);
                    GetWindowTextW(c->edtM, b3, 32);
                    try { c->r = std::stoi(b1); c->c = std::stoi(b2); c->m = std::stoi(b3); } catch (...) {}
                    c->loop.accepted = true;
                    c->loop.done = true;
                } else if (LOWORD(w) == IDCANCEL) {
                    c->loop.done = true;
                }
                return 0;
            }
            return DefWindowProcW(h, m, w, l);
        };
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"Win7MineCustomDlg";
        RegisterClassExW(&wc);
        reg = true;
    }

    RECT pr{}; GetWindowRect(hwnd_, &pr);
    int dw = S(320), dh = S(228);
    ctx.loop.dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, L"Win7MineCustomDlg", L"自定义扫雷棋盘",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        pr.left + (pr.right - pr.left - dw) / 2, pr.top + (pr.bottom - pr.top - dh) / 2,
        dw, dh, hwnd_, nullptr, hInst_, &ctx);

    auto mk = [&](const wchar_t* cls, const wchar_t* txt, DWORD st, DWORD ex, int x, int y, int w, int h, WORD id = 0) {
        HWND cw = CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | st,
                                  S(x), S(y), S(w), S(h), ctx.loop.dlg, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), hInst_, nullptr);
        SendMessageW(cw, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        return cw;
    };

    mk(L"STATIC", L"高度 (行数 9~24):", SS_LEFT, 0, 20, 22, 145, 22);
    ctx.edtR = mk(L"EDIT", L"16", ES_NUMBER | WS_TABSTOP, WS_EX_CLIENTEDGE, 175, 18, 105, 28);
    mk(L"STATIC", L"宽度 (列数 9~30):", SS_LEFT, 0, 20, 60, 145, 22);
    ctx.edtC = mk(L"EDIT", L"20", ES_NUMBER | WS_TABSTOP, WS_EX_CLIENTEDGE, 175, 56, 105, 28);
    mk(L"STATIC", L"地雷数 (10~668):", SS_LEFT, 0, 20, 98, 145, 22);
    ctx.edtM = mk(L"EDIT", L"55", ES_NUMBER | WS_TABSTOP, WS_EX_CLIENTEDGE, 175, 94, 105, 28);

    mk(L"BUTTON", L"确定", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 96, 144, 88, 32, IDOK);
    mk(L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 0, 192, 144, 88, 32, IDCANCEL);

    ctx.loop.run();
    if (ctx.loop.accepted) {
        minesweeper_->setCustomBoard(ctx.r, ctx.c, ctx.m);
        needsRedraw_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void AppWindow::showHelpDialog() {
    MessageBoxW(hwnd_,
                L"【操作指南与快捷键】\n"
                L"• 纸牌 / 蜘蛛纸牌 / 空当接龙：\n"
                L"  - 支持鼠标拖拽、单击选牌移牌、双击自动收牌、右键安全收牌。\n"
                L"  - 窗口可直接最大化，牌面自动等比铺满视野；也可用 Ctrl++ / Ctrl+- 自由缩放。\n"
                L"• 扫雷：\n"
                L"  - 左键翻开，右键插旗/问号；中键、双击或左右键同按快速展开周围（Chording）。\n\n"
                L"【DeepSeek AI 底层引擎辅助】\n"
                L"• F1：DeepSeek 调用底层 C++20 求解器与规则工具给出最优走法并高亮\n"
                L"• F3：AI 自动执行推荐一步\n"
                L"• F5：开启/关闭 AI 自动代打\n"
                L"• H ：本地 C++20 深度求解器即时提示\n"
                L"• F4：显示/隐藏右侧 AI 面板   |   F2：新游戏   |   Ctrl+Z：撤销",
                L"操作与快捷键说明", MB_OK | MB_ICONINFORMATION);
}

void AppWindow::ensureBackBuffer(int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (memDC_ && bufW_ == w && bufH_ == h) return;
    releaseBackBuffer();
    HDC screenDC = GetDC(hwnd_);
    memDC_ = CreateCompatibleDC(screenDC);
    memBmp_ = CreateCompatibleBitmap(screenDC, w, h);
    SelectObject(memDC_, memBmp_);
    ReleaseDC(hwnd_, screenDC);
    bufW_ = w;
    bufH_ = h;
}

void AppWindow::releaseBackBuffer() {
    if (memBmp_) { DeleteObject(memBmp_); memBmp_ = nullptr; }
    if (memDC_) { DeleteDC(memDC_); memDC_ = nullptr; }
    bufW_ = bufH_ = 0;
}

void AppWindow::renderLobby(HDC hdc, float w, float h) {
    using namespace Gdiplus;

    int iw = std::max(1, static_cast<int>(std::ceil(w)));
    int ih = std::max(1, static_cast<int>(std::ceil(h)));
    if (!lobbyBgCache_.valid() || lobbyBgCache_.w != iw || lobbyBgCache_.h != ih) {
        if (lobbyBgCache_.create(iw, ih)) {
            Graphics bgG(lobbyBgCache_.hdc);
            bgG.SetSmoothingMode(SmoothingModeAntiAlias);
            LinearGradientBrush bg(
                PointF(0, 0), PointF(w, h),
                Color(255, 16, 62, 118),
                Color(255, 10, 34, 68));
            bgG.FillRectangle(&bg, 0.0f, 0.0f, w, h);

            GraphicsPath glow;
            glow.AddEllipse(-w * 0.2f, -h * 0.3f, w * 1.1f, h * 0.9f);
            PathGradientBrush aura(&glow);
            aura.SetCenterPoint(PointF(w * 0.35f, h * 0.18f));
            aura.SetCenterColor(Color(95, 78, 198, 245));
            Color surr[1] = { Color(0, 10, 42, 85) };
            int cnt = 1;
            aura.SetSurroundColors(surr, &cnt);
            bgG.FillRectangle(&aura, 0.0f, 0.0f, w, h);
        }
    }
    lobbyBgCache_.blitOpaque(hdc, 0, 0);

    Graphics g(hdc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

    FontFamily ff(L"Microsoft YaHei UI");
    Font titleFont(&ff, SF(32.0f), FontStyleBold, UnitPixel);
    Font subFont(&ff, SF(15.0f), FontStyleRegular, UnitPixel);
    StringFormat centerFmt;
    centerFmt.SetAlignment(StringAlignmentCenter);
    centerFmt.SetLineAlignment(StringAlignmentCenter);

    SolidBrush whiteB(Color(255, 245, 250, 255));
    SolidBrush subB(Color(215, 185, 224, 250));
    g.DrawString(L"Windows 7 经典游戏合集", -1, &titleFont, Gdiplus::RectF(0, SF(26), w, SF(48)), &centerFmt, &whiteB);
    g.DrawString(L"纯原生 C++20 高帧引擎 · 内置求解器 · DeepSeek-V4.1-Flash-1017 底层工具辅助",
                 -1, &subFont, Gdiplus::RectF(0, SF(78), w, SF(28)), &centerFmt, &subB);

    struct TileInfo {
        const wchar_t* title;
        const wchar_t* desc;
        const wchar_t* badge;
        Color accent;
    };
    const TileInfo tiles[4] = {
        { L"纸牌 (Solitaire)", L"经典 Klondike 接龙，支持翻一张/翻三张、自动收牌、平滑飞行动画与多步束搜索求解器", L"快捷键 1", Color(255, 42, 168, 92) },
        { L"蜘蛛纸牌 (Spider)", L"支持单花色/双花色/四花色，支持任意子顺子拆分、自动收套与深度策略求解器", L"快捷键 2", Color(255, 58, 134, 224) },
        { L"空当接龙 (FreeCell)", L"内置微软原版 100 万牌局算法、超级连移、安全自动收牌与 A* 深度搜索求解器", L"快捷键 3", Color(255, 214, 142, 36) },
        { L"扫雷 (Minesweeper)", L"Win7 琉璃蓝 3D 质感，首步安全、双键展开与精确 CSP 全排列概率求解器", L"快捷键 4", Color(255, 210, 68, 76) }
    };

    float gridW = std::min(SF(920.0f), w - SF(64.0f));
    float gridH = std::min(SF(480.0f), h - SF(215.0f));
    float gap = SF(22.0f);
    float cw = (gridW - gap) * 0.5f;
    float ch = (gridH - gap) * 0.5f;
    float startX = (w - gridW) * 0.5f;
    float startY = SF(124.0f) + std::max(0.0f, (h - SF(215.0f) - gridH) * 0.35f);

    Font cardTitleFont(&ff, SF(21.0f), FontStyleBold, UnitPixel);
    Font cardDescFont(&ff, SF(13.5f), FontStyleRegular, UnitPixel);
    Font badgeFont(&ff, SF(12.0f), FontStyleBold, UnitPixel);

    for (int i = 0; i < 4; ++i) {
        int col = i % 2;
        int row = i / 2;
        float x = startX + col * (cw + gap);
        float y = startY + row * (ch + gap);
        bool hov = (i == lobbyHoverIdx_);
        if (hov) y -= SF(4.0f);
        lobbyCardRects_[i] = { x, y, cw, ch };

        GraphicsPath sp;
        render::addRoundedRectPath(sp, x + SF(4), y + SF(6), cw, ch, SF(14.0f));
        SolidBrush sh(Color(hov ? 105 : 65, 0, 0, 0));
        g.FillPath(&sh, &sp);

        GraphicsPath cp;
        render::addRoundedRectPath(cp, x, y, cw, ch, SF(14.0f));
        LinearGradientBrush glass(
            PointF(x, y), PointF(x, y + ch),
            hov ? Color(240, 248, 253, 255) : Color(225, 234, 246, 255),
            hov ? Color(240, 214, 234, 253) : Color(220, 200, 222, 244));
        g.FillPath(&glass, &cp);

        Pen border(hov ? Color(255, 255, 215, 70) : Color(190, 140, 190, 240), hov ? 2.6f : 1.5f);
        g.DrawPath(&border, &cp);

        float ix = x + SF(20.0f);
        float iy = y + (ch - SF(88.0f)) * 0.5f;
        if (i < 3) {
            Card c1{ i == 0 ? Suit::Hearts : (i == 1 ? Suit::Spades : Suit::Diamonds), static_cast<uint8_t>(i == 0 ? 1 : (i == 1 ? 13 : 12)), true };
            Card c2{ i == 1 ? Suit::Spades : Suit::Clubs, static_cast<uint8_t>(i == 0 ? 13 : 1), true };
            render::drawCard(g, c2, { ix, iy + SF(6.0f), SF(56.0f), SF(78.0f) });
            render::drawCard(g, c1, { ix + SF(20.0f), iy, SF(56.0f), SF(78.0f) });
        } else {
            float sq = SF(38.0f);
            for (int r = 0; r < 2; ++r) {
                for (int c = 0; c < 2; ++c) {
                    float tx = ix + c * (sq + SF(2.0f));
                    float ty = iy + SF(6.0f) + r * (sq + SF(2.0f));
                    LinearGradientBrush tb(PointF(tx, ty), PointF(tx, ty + sq),
                                           Color(255, 92, 154, 232), Color(255, 42, 98, 178));
                    g.FillRectangle(&tb, tx, ty, sq, sq);
                    Pen tp(Color(255, 28, 65, 124), 1.0f);
                    g.DrawRectangle(&tp, tx, ty, sq, sq);
                }
            }
            SolidBrush mineB(Color(255, 28, 32, 42));
            g.FillEllipse(&mineB, ix + sq + SF(11.0f), iy + SF(15.0f), SF(20.0f), SF(20.0f));
            SolidBrush flagB(Color(255, 238, 42, 48));
            PointF fl[3] = { PointF(ix + SF(15), iy + SF(15)), PointF(ix + SF(31), iy + SF(22)), PointF(ix + SF(15), iy + SF(30)) };
            g.FillPolygon(&flagB, fl, 3);
        }

        float tx = x + SF(112.0f);
        float tw = cw - SF(128.0f);
        StringFormat leftFmt;
        leftFmt.SetAlignment(StringAlignmentNear);
        leftFmt.SetLineAlignment(StringAlignmentNear);

        SolidBrush titleInk(Color(255, 16, 40, 74));
        SolidBrush descInk(Color(255, 58, 78, 104));
        g.DrawString(tiles[i].title, -1, &cardTitleFont, Gdiplus::RectF(tx, y + SF(20.0f), tw, SF(32.0f)), &leftFmt, &titleInk);
        g.DrawString(tiles[i].desc, -1, &cardDescFont, Gdiplus::RectF(tx, y + SF(56.0f), tw, ch - SF(98.0f)), &leftFmt, &descInk);

        GraphicsPath bp;
        render::addRoundedRectPath(bp, tx, y + ch - SF(38.0f), SF(88.0f), SF(24.0f), SF(12.0f));
        SolidBrush accB(tiles[i].accent);
        g.FillPath(&accB, &bp);
        g.DrawString(tiles[i].badge, -1, &badgeFont, Gdiplus::RectF(tx, y + ch - SF(38.0f), SF(88.0f), SF(24.0f)), &centerFmt, &whiteB);
    }

    float btnW = SF(360.0f);
    float btnH = SF(42.0f);
    lobbyApiBtnRect_ = { (w - btnW) * 0.5f, startY + gridH + SF(24.0f), btnW, btnH };
    GraphicsPath ap;
    render::addRoundedRectPath(ap, lobbyApiBtnRect_.x, lobbyApiBtnRect_.y, lobbyApiBtnRect_.w, lobbyApiBtnRect_.h, btnH * 0.5f);
    SolidBrush ab(lobbyApiHover_ ? Color(225, 46, 132, 224) : Color(185, 22, 74, 138));
    g.FillPath(&ab, &ap);
    Pen apen(Color(215, 140, 210, 255), 1.4f);
    g.DrawPath(&apen, &ap);

    std::wstring apiLabel = aiClient_.hasApiKey()
                                ? L"DeepSeek AI 已就绪 (" + utf8ToWide(aiClient_.config().model) + L") · 点击配置"
                                : L"配置 DeepSeek-V4.1-Flash-1017 API Key";
    g.DrawString(apiLabel.c_str(), -1, &badgeFont,
                 Gdiplus::RectF(lobbyApiBtnRect_.x, lobbyApiBtnRect_.y, lobbyApiBtnRect_.w, lobbyApiBtnRect_.h),
                 &centerFmt, &whiteB);
}

void AppWindow::renderStatusBar(Gdiplus::Graphics& g, float w, float h) {
    using namespace Gdiplus;
    float sh = SF(static_cast<float>(statusBarHeightDip_));
    float sy = h - sh;
    LinearGradientBrush sb(
        PointF(0, sy), PointF(0, h),
        Color(255, 236, 243, 252),
        Color(255, 214, 227, 242));
    g.FillRectangle(&sb, 0.0f, sy, w, sh);
    Pen topLine(Color(255, 160, 182, 208), 1.0f);
    g.DrawLine(&topLine, 0.0f, sy, w, sy);

    FontFamily ff(L"Microsoft YaHei UI");
    Font f(&ff, SF(13.0f), FontStyleRegular, UnitPixel);
    SolidBrush tb(Color(255, 28, 46, 72));

    std::wstring left = L"Windows 7 经典游戏大厅";
    std::wstring center = L"窗口可最大化铺满牌面 · Ctrl++/- 调节缩放 · F1 召唤 DeepSeek";
    std::wstring right = L"缩放: " + std::to_wstring(static_cast<int>(std::round(boardZoom_ * 100.0f))) + L"%";

    if (const auto* gm = currentGame()) {
        left = gm->statusLeft();
        center = gm->statusCenter();
        right = gm->statusRight() + L"   |   缩放: " + std::to_wstring(static_cast<int>(std::round(boardZoom_ * 100.0f))) + L"%";
    }

    StringFormat sfL, sfC, sfR;
    sfL.SetAlignment(StringAlignmentNear); sfL.SetLineAlignment(StringAlignmentCenter);
    sfC.SetAlignment(StringAlignmentCenter); sfC.SetLineAlignment(StringAlignmentCenter);
    sfR.SetAlignment(StringAlignmentFar); sfR.SetLineAlignment(StringAlignmentCenter);

    g.DrawString(left.c_str(), -1, &f, Gdiplus::RectF(SF(12.0f), sy, w * 0.34f, sh), &sfL, &tb);
    g.DrawString(center.c_str(), -1, &f, Gdiplus::RectF(w * 0.25f, sy, w * 0.50f, sh), &sfC, &tb);
    g.DrawString(right.c_str(), -1, &f, Gdiplus::RectF(w * 0.65f, sy, w * 0.35f - SF(14.0f), sh), &sfR, &tb);
}

void AppWindow::paintCanvas(HDC hdc) {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int fullW = rc.right - rc.left;
    int fullH = rc.bottom - rc.top;
    if (fullW <= 0 || fullH <= 0) return;

    int sbPx = S(sidebarWidthDip_);
    int statusPx = S(statusBarHeightDip_);
    int sbW = (sidebarVisible_ && fullW > sbPx + S(320)) ? sbPx : 0;
    int canvasW = fullW - sbW;
    int canvasH = std::max(1, fullH - statusPx);

    ensureBackBuffer(fullW, fullH);

    int savedDC = SaveDC(memDC_);
    IntersectClipRect(memDC_, 0, 0, canvasW, canvasH);
    if (auto* gm = currentGame()) {
        gm->render(memDC_, static_cast<float>(canvasW), static_cast<float>(canvasH), animTime_);
    } else {
        renderLobby(memDC_, static_cast<float>(canvasW), static_cast<float>(canvasH));
    }
    RestoreDC(memDC_, savedDC);

    {
        Gdiplus::Graphics g(memDC_);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        if (sbW > 0) {
            renderSidebarChrome(g, static_cast<float>(canvasW), 0.0f, static_cast<float>(sbW), static_cast<float>(canvasH));
        }

        renderStatusBar(g, static_cast<float>(fullW), static_cast<float>(fullH));
    }

    BitBlt(hdc, 0, 0, fullW, fullH, memDC_, 0, 0, SRCCOPY);
}

void AppWindow::handleCommand(WORD id) {
    if (id >= IDM_MODE_BASE && id < IDM_MODE_BASE + 10) {
        if (auto* g = currentGame()) {
            stopAiAutoPlay();
            g->setMode(static_cast<int>(id - IDM_MODE_BASE));
            updateModeMenuChecks();
            pendingActionCode_.clear();
            needsRedraw_ = true;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }

    switch (id) {
        case IDM_LOBBY: switchGame(GameKind::Lobby); break;
        case IDM_GAME_SOLITAIRE: switchGame(GameKind::Solitaire); break;
        case IDM_GAME_SPIDER: switchGame(GameKind::Spider); break;
        case IDM_GAME_FREECELL: switchGame(GameKind::FreeCell); break;
        case IDM_GAME_MINESWEEPER: switchGame(GameKind::Minesweeper); break;

        case IDM_NEW_GAME:
            stopAiAutoPlay();
            if (auto* g = currentGame()) {
                g->newGame();
                pendingActionCode_.clear();
                autoCompleting_ = false;
                needsRedraw_ = true;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case IDM_RESTART:
            stopAiAutoPlay();
            if (auto* g = currentGame()) {
                g->restartDeal();
                pendingActionCode_.clear();
                autoCompleting_ = false;
                needsRedraw_ = true;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case IDM_UNDO:
            stopAiAutoPlay();
            if (auto* g = currentGame()) {
                g->undo();
                pendingActionCode_.clear();
                needsRedraw_ = true;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case IDM_AUTOCOMPLETE:
            if (auto* g = currentGame(); g && g->canAutoComplete()) {
                autoCompleting_ = true;
                SetTimer(hwnd_, TIMER_AUTOCOMPLETE, 80, nullptr);
            } else {
                MessageBoxW(hwnd_, L"当发牌堆/废牌堆清空且桌面所有牌都已翻开时，才能一键自动收牌！", L"自动收牌", MB_OK | MB_ICONINFORMATION);
            }
            break;
        case IDM_FREECELL_DEAL:
            showFreeCellDealDialog();
            break;
        case IDM_MINE_CUSTOM:
            showMinesweeperCustomDialog();
            break;
        case IDM_EXIT:
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            break;

        case IDM_VIEW_ZOOM_IN:
            applyBoardZoom(boardZoom_ + 0.10f);
            break;
        case IDM_VIEW_ZOOM_OUT:
            applyBoardZoom(boardZoom_ - 0.10f);
            break;
        case IDM_VIEW_ZOOM_RESET:
            applyBoardZoom(1.0f);
            break;

        case IDM_AI_HINT:
        case IDC_BTN_AI_HINT:
            triggerDeepSeekRequest("请调用底层求解器核验当前盘面，为我推荐胜率最高的下一步并简要解释。", false, false);
            break;
        case IDM_AI_STEP:
        case IDC_BTN_AI_STEP:
            executePendingOrAskAi();
            break;
        case IDM_AI_AUTOPLAY:
        case IDC_BTN_AI_AUTOPLAY:
            if (aiAutoPlaying_) {
                stopAiAutoPlay(L"已暂停");
            } else if (currentGame()) {
                aiAutoPlaying_ = true;
                autoPlayStepCounter_ = 0;
                updateSidebarStatus();
                appendAiLog(L"▶ 开启极速 AI 自动代打（按 F5 随时暂停）");
                SetTimer(hwnd_, TIMER_AI_AUTOPLAY, 280, nullptr);
                triggerDeepSeekRequest("选最优一步并一句话说明。", true, false);
            } else {
                appendAiLog(L"请先进入一款游戏。");
            }
            break;
        case IDM_AI_ANALYZE:
        case IDC_BTN_AI_ANALYZE:
            triggerDeepSeekRequest("请结合底层求解器评估当前局势：胜率如何、关键突破口在哪里、有哪些需要避开的死局风险，并推荐最优先的一步。", false, true);
            break;
        case IDM_LOCAL_HINT:
        case IDC_BTN_LOCAL_HINT:
            triggerLocalHint();
            break;
        case IDM_TOGGLE_SIDEBAR:
            sidebarVisible_ = !sidebarVisible_;
            CheckMenuItem(hMenu_, IDM_TOGGLE_SIDEBAR, MF_BYCOMMAND | (sidebarVisible_ ? MF_CHECKED : MF_UNCHECKED));
            layoutChildren();
            break;
        case IDM_AI_SETTINGS:
        case IDC_BTN_AI_SETTINGS:
            showApiSettingsDialog();
            break;
        case IDC_BTN_CLEAR_LOG:
            setAiLog(L"已清空记录。按 F1 召唤 DeepSeek AI 领航，或按 H 使用本地求解器。");
            break;
        case IDC_BTN_AI_SEND:
            triggerCustomAiQuestion();
            break;

        case IDM_HELP_RULES:
            showHelpDialog();
            break;
        case IDM_HELP_ABOUT:
            MessageBoxW(hwnd_,
                        L"Windows 7 经典游戏合集 (纯原生 C++20 高帧引擎版)\n\n"
                        L"• 纸牌 / 蜘蛛纸牌 / 空当接龙(原版百万牌局) / 扫雷(琉璃蓝3D)\n"
                        L"• 内置 C++20 底层深度求解器（A* / 多步束搜索 / 扫雷精确 CSP 全排列概率）\n"
                        L"• 原生 WinHTTP 接入 DeepSeek-V4.1-Flash-1017 多轮工具调用 (Tool Calling)\n"
                        L"• 全高分屏 Per-Monitor V2 DPI 自适应铺满 + 硬件 VSync 满帧动画",
                        L"关于本软件", MB_OK | MB_ICONINFORMATION);
            break;
    }
}

LRESULT CALLBACK AppWindow::staticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    AppWindow* self = reinterpret_cast<AppWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<AppWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    }
    if (self) return self->wndProc(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT AppWindow::wndProc(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_DPICHANGED: {
            const RECT* suggested = reinterpret_cast<const RECT*>(lp);
            refreshDpiFonts();
            if (suggested) {
                SetWindowPos(hwnd_, nullptr,
                             suggested->left, suggested->top,
                             suggested->right - suggested->left,
                             suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            layoutChildren();
            return 0;
        }

        case WM_SIZE:
            layoutChildren();
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_DRAWITEM:
            drawModernButton(reinterpret_cast<DRAWITEMSTRUCT*>(lp));
            return TRUE;

        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            HWND ctrl = reinterpret_cast<HWND>(lp);
            if (ctrl == edtAiLog_) {
                SetBkColor(hdc, RGB(252, 254, 255));
                SetTextColor(hdc, RGB(26, 40, 62));
                return reinterpret_cast<LRESULT>(logBgBrush_);
            }
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(22, 46, 78));
            return reinterpret_cast<LRESULT>(sidebarBgBrush_);
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetBkColor(hdc, RGB(252, 254, 255));
            SetTextColor(hdc, RGB(24, 38, 60));
            return reinterpret_cast<LRESULT>(logBgBrush_);
        }

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd_, &ps);
            paintCanvas(hdc);
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_TIMER: {
            if (wp == TIMER_ANIM) {
                if (!isFrameAnimating()) {
                    stepFrame();
                    if (currentGame()) {
                        int sec = static_cast<int>(animTime_);
                        if (sec != lastDisplayedSec_) {
                            lastDisplayedSec_ = sec;
                            needsRedraw_ = true;
                        }
                    }
                }
            } else if (wp == TIMER_AUTOCOMPLETE) {
                if (auto* g = currentGame(); g && g->stepAutoComplete()) {
                    needsRedraw_ = true;
                } else {
                    autoCompleting_ = false;
                    KillTimer(hwnd_, TIMER_AUTOCOMPLETE);
                }
            } else if (wp == TIMER_AI_AUTOPLAY) {
                if (!aiAutoPlaying_) {
                    KillTimer(hwnd_, TIMER_AI_AUTOPLAY);
                } else if (!aiBusy_ && !autoCompleting_) {
                    if (auto* g = currentGame(); g && !g->isWon() && !g->isLost()) {
                        if (!g->isAnimating()) {
                            autoPlayStepCounter_++;
                            // Turbo Hybrid Auto-Play: smooth 280ms/step execution via C++20 deep solver,
                            // with a 1-RTT DeepSeek strategic checkpoint every 6 steps (or on deal/guess forks)!
                            auto hint = g->computeLocalHint();
                            bool isCriticalFork = !hint.valid ||
                                                  hint.actionCode == "DEAL" ||
                                                  hint.actionCode == "DRAW" ||
                                                  (autoPlayStepCounter_ % 6 == 0);
                            if (isCriticalFork && aiClient_.hasApiKey()) {
                                triggerDeepSeekRequest("关键节点校验：选最优一步并一句话说理由。", true, false);
                            } else if (hint.valid && g->executeActionCode(hint.actionCode)) {
                                appendAiLog(L"▶ " + hint.summary);
                                needsRedraw_ = true;
                                if (g->isWon()) stopAiAutoPlay(L"🎉 已通关胜利！");
                                else if (g->isLost()) stopAiAutoPlay(L"踩雷结束");
                            } else {
                                stopAiAutoPlay(L"暂无合法步");
                            }
                        }
                    } else {
                        stopAiAutoPlay();
                    }
                }
            }
            return 0;
        }

        case WM_COMMAND:
            handleCommand(LOWORD(wp));
            return 0;

        case WM_APP_AI_RESULT:
            onAiResult(reinterpret_cast<AIAsyncPayload*>(lp));
            return 0;

        case WM_KEYDOWN: {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (wp == VK_F1) { handleCommand(IDM_AI_HINT); return 0; }
            if (wp == VK_F2) { handleCommand(IDM_NEW_GAME); return 0; }
            if (wp == VK_F3) { handleCommand(IDM_AI_STEP); return 0; }
            if (wp == VK_F4) { handleCommand(IDM_TOGGLE_SIDEBAR); return 0; }
            if (wp == VK_F5) { handleCommand(IDM_AI_AUTOPLAY); return 0; }
            if (wp == 'H' && !ctrl) { handleCommand(IDM_LOCAL_HINT); return 0; }
            if (ctrl && wp == 'Z') { handleCommand(IDM_UNDO); return 0; }
            if (ctrl && wp == 'R') { handleCommand(IDM_RESTART); return 0; }
            if (ctrl && (wp == VK_OEM_PLUS || wp == VK_ADD)) { handleCommand(IDM_VIEW_ZOOM_IN); return 0; }
            if (ctrl && (wp == VK_OEM_MINUS || wp == VK_SUBTRACT)) { handleCommand(IDM_VIEW_ZOOM_OUT); return 0; }
            if (ctrl && (wp == '0' || wp == VK_NUMPAD0)) { handleCommand(IDM_VIEW_ZOOM_RESET); return 0; }
            if (wp == '1' && !ctrl) { switchGame(GameKind::Solitaire); return 0; }
            if (wp == '2' && !ctrl) { switchGame(GameKind::Spider); return 0; }
            if (wp == '3' && !ctrl) { switchGame(GameKind::FreeCell); return 0; }
            if (wp == '4' && !ctrl) { switchGame(GameKind::Minesweeper); return 0; }
            if (wp == VK_ESCAPE && activeKind_ != GameKind::Lobby) { switchGame(GameKind::Lobby); return 0; }
            return 0;
        }

        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN: {
            SetFocus(hwnd_);
            float x = static_cast<float>(GET_X_LPARAM(lp));
            float y = static_cast<float>(GET_Y_LPARAM(lp));

            RECT rc{}; GetClientRect(hwnd_, &rc);
            int sbPx = S(sidebarWidthDip_);
            int sbW = (sidebarVisible_ && rc.right > sbPx + S(320)) ? sbPx : 0;
            if (x >= rc.right - sbW || y >= rc.bottom - S(statusBarHeightDip_)) return 0;

            if (activeKind_ == GameKind::Lobby) {
                if (msg == WM_LBUTTONDOWN) {
                    const GameKind kinds[4] = { GameKind::Solitaire, GameKind::Spider, GameKind::FreeCell, GameKind::Minesweeper };
                    for (int i = 0; i < 4; ++i) {
                        if (lobbyCardRects_[i].contains(x, y)) {
                            switchGame(kinds[i]);
                            return 0;
                        }
                    }
                    if (lobbyApiBtnRect_.contains(x, y)) {
                        showApiSettingsDialog();
                        return 0;
                    }
                }
                return 0;
            }

            stopAiAutoPlay();
            SetCapture(hwnd_);
            if (auto* g = currentGame()) {
                bool changed = false;
                if (msg == WM_MBUTTONDOWN) changed = g->onMiddleDown(x, y);
                else changed = g->onMouseDown(x, y, msg == WM_LBUTTONDOWN, msg == WM_RBUTTONDOWN);
                if (changed) { needsRedraw_ = true; InvalidateRect(hwnd_, nullptr, FALSE); }
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            float x = static_cast<float>(GET_X_LPARAM(lp));
            float y = static_cast<float>(GET_Y_LPARAM(lp));
            if (activeKind_ == GameKind::Lobby) {
                int hov = -1;
                for (int i = 0; i < 4; ++i) {
                    if (lobbyCardRects_[i].contains(x, y)) { hov = i; break; }
                }
                bool apiH = lobbyApiBtnRect_.contains(x, y);
                if (hov != lobbyHoverIdx_ || apiH != lobbyApiHover_) {
                    lobbyHoverIdx_ = hov;
                    lobbyApiHover_ = apiH;
                    SetCursor(LoadCursorW(nullptr, (hov >= 0 || apiH) ? IDC_HAND : IDC_ARROW));
                    needsRedraw_ = true;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            }
            if (auto* g = currentGame()) {
                bool lDown = (wp & MK_LBUTTON) != 0;
                bool rDown = (wp & MK_RBUTTON) != 0;
                if (g->onMouseMove(x, y, lDown, rDown)) {
                    needsRedraw_ = true;
                }
            }
            return 0;
        }

        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP: {
            if (GetCapture() == hwnd_) ReleaseCapture();
            float x = static_cast<float>(GET_X_LPARAM(lp));
            float y = static_cast<float>(GET_Y_LPARAM(lp));
            if (auto* g = currentGame()) {
                bool changed = false;
                if (msg == WM_MBUTTONUP) changed = g->onMiddleUp(x, y);
                else changed = g->onMouseUp(x, y, msg == WM_LBUTTONUP, msg == WM_RBUTTONUP);
                if (changed) { needsRedraw_ = true; InvalidateRect(hwnd_, nullptr, FALSE); }
            }
            return 0;
        }

        case WM_LBUTTONDBLCLK: {
            float x = static_cast<float>(GET_X_LPARAM(lp));
            float y = static_cast<float>(GET_Y_LPARAM(lp));
            if (auto* g = currentGame()) {
                if (g->onDoubleClick(x, y)) { needsRedraw_ = true; InvalidateRect(hwnd_, nullptr, FALSE); }
            }
            return 0;
        }

        case WM_DESTROY:
            KillTimer(hwnd_, TIMER_ANIM);
            KillTimer(hwnd_, TIMER_AUTOCOMPLETE);
            KillTimer(hwnd_, TIMER_AI_AUTOPLAY);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace w7
