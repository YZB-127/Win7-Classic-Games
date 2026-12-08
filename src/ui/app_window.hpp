#pragma once

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <memory>
#include <string>
#include <array>
#include <atomic>

#include "common/types.hpp"
#include "common/ai_client.hpp"
#include "games/game_base.hpp"
#include "games/solitaire.hpp"
#include "games/spider.hpp"
#include "games/freecell.hpp"
#include "games/minesweeper.hpp"

namespace w7 {

class AppWindow {
public:
    AppWindow();
    ~AppWindow();

    bool create(HINSTANCE hInst, int nCmdShow, GameKind initialGame = GameKind::Lobby);
    int runMessageLoop();

private:
    static constexpr UINT WM_APP_AI_RESULT = WM_APP + 101;
    static constexpr UINT_PTR TIMER_ANIM = 1;
    static constexpr UINT_PTR TIMER_AUTOCOMPLETE = 2;
    static constexpr UINT_PTR TIMER_AI_AUTOPLAY = 3;

    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    HMENU hMenu_ = nullptr;
    HMENU hModeMenu_ = nullptr;
    HFONT uiFont_ = nullptr;
    HFONT uiBoldFont_ = nullptr;
    HFONT uiLogFont_ = nullptr;
    HBRUSH sidebarBgBrush_ = nullptr;
    HBRUSH logBgBrush_ = nullptr;

    // True Per-Monitor DPI scaling + user view zoom
    float dpiScale_ = 1.0f;
    float boardZoom_ = 1.0f;
    int S(int dip) const noexcept { return std::max(1, static_cast<int>(std::round(dip * dpiScale_))); }
    float SF(float dip) const noexcept { return dip * dpiScale_; }

    // Right-side redesigned AI Assistant panel controls
    bool sidebarVisible_ = true;
    int sidebarWidthDip_ = 360;
    int statusBarHeightDip_ = 32;
    int headerCardHeightDip_ = 88;

    HWND btnAiHint_ = nullptr;
    HWND btnAiStep_ = nullptr;
    HWND btnAiAutoPlay_ = nullptr;
    HWND btnAiAnalyze_ = nullptr;
    HWND btnLocalHint_ = nullptr;
    HWND btnAiSettings_ = nullptr;
    HWND btnClearLog_ = nullptr;
    HWND edtAiLog_ = nullptr;
    HWND edtAiInput_ = nullptr;
    HWND btnAiSend_ = nullptr;

    // Games
    GameKind activeKind_ = GameKind::Lobby;
    std::unique_ptr<SolitaireGame> solitaire_;
    std::unique_ptr<SpiderGame> spider_;
    std::unique_ptr<FreeCellGame> freecell_;
    std::unique_ptr<MinesweeperGame> minesweeper_;

    // Lobby hover tracking
    int lobbyHoverIdx_ = -1;
    std::array<RectF, 4> lobbyCardRects_{};
    RectF lobbyApiBtnRect_{};
    bool lobbyApiHover_ = false;

    // Double buffer for canvas + cached lobby backdrop
    HDC memDC_ = nullptr;
    HBITMAP memBmp_ = nullptr;
    int bufW_ = 0;
    int bufH_ = 0;
    render::Sprite lobbyBgCache_;

    // High-precision timing (QPC)
    LARGE_INTEGER qpcFreq_{};
    LARGE_INTEGER lastQpc_{};
    float animTime_ = 0.0f;
    int lastDisplayedSec_ = -1;
    bool autoCompleting_ = false;
    bool needsRedraw_ = true;

    // DeepSeek AI state
    DeepSeekClient aiClient_;
    std::atomic<uint64_t> aiRequestSeq_{ 0 };
    bool aiBusy_ = false;
    bool aiAutoPlaying_ = false;
    int autoPlayStepCounter_ = 0;
    std::string pendingActionCode_;
    std::vector<std::wstring> logHistory_;

    struct AIAsyncPayload {
        uint64_t seq = 0;
        bool autoExecute = false;
        AIResponse response;
        std::shared_ptr<AIToolSession> session;
    };

    IGame* currentGame();
    const IGame* currentGame() const;

    void refreshDpiFonts();
    void applyBoardZoom(float newZoom);
    void switchGame(GameKind kind);
    void rebuildMenus();
    void updateModeMenuChecks();
    void createSidebarControls();
    void layoutChildren();
    void updateSidebarStatus();
    void appendAiLog(const std::wstring& block);
    void setAiLog(const std::wstring& text);
    void stopAiAutoPlay(const std::wstring& reason = L"");

    // AI workflows
    void triggerLocalHint();
    void triggerDeepSeekRequest(const std::string& modePrompt, bool autoExecute, bool analysisOnly = false);
    void triggerCustomAiQuestion();
    void executePendingOrAskAi();
    void onAiResult(AIAsyncPayload* payload);

    // Dialogs
    void showApiSettingsDialog();
    void showFreeCellDealDialog();
    void showMinesweeperCustomDialog();
    void showHelpDialog();

    // Rendering
    void ensureBackBuffer(int w, int h);
    void releaseBackBuffer();
    void paintCanvas(HDC hdc);
    void renderLobby(HDC hdc, float w, float h);
    void renderSidebarChrome(Gdiplus::Graphics& g, float x, float y, float w, float h);
    void renderStatusBar(Gdiplus::Graphics& g, float w, float h);
    void drawModernButton(DRAWITEMSTRUCT* dis);
    bool isFrameAnimating() const;
    void stepFrame();

    // Window procedure
    static LRESULT CALLBACK staticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT wndProc(UINT msg, WPARAM wp, LPARAM lp);
    void handleCommand(WORD id);
};

} // namespace w7
