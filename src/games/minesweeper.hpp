#pragma once

#include "games/game_base.hpp"
#include "common/card_renderer.hpp"
#include <array>
#include <vector>

namespace w7 {

class MinesweeperGame : public IGame {
public:
    MinesweeperGame();

    GameKind kind() const override { return GameKind::Minesweeper; }
    std::wstring displayName() const override { return L"扫雷 (Minesweeper)"; }

    void newGame() override;
    void restartDeal() override;
    bool canUndo() const override { return !undoStack_.empty() && !won_; }
    void undo() override;

    std::vector<std::wstring> modeNames() const override {
        return { L"初级 (9×9, 10雷)", L"中级 (16×16, 40雷)", L"高级 (30×16, 99雷)" };
    }
    int currentMode() const override { return mode_; }
    void setMode(int modeIndex) override;
    void setCustomBoard(int rows, int cols, int mines);

    void updateLayout(float width, float height) override;
    void render(HDC hdc, float width, float height, float animTime) override;
    void onTick(float dt) override;
    bool isAnimating() const override { return visualHint_.active || won_; }

    bool onMouseDown(float x, float y, bool leftButton, bool rightButton) override;
    bool onMouseMove(float x, float y, bool leftDown, bool rightDown) override;
    bool onMouseUp(float x, float y, bool leftButton, bool rightButton) override;
    bool onDoubleClick(float x, float y) override;
    bool onMiddleDown(float x, float y) override;
    bool onMiddleUp(float x, float y) override;

    bool isWon() const override { return won_; }
    bool isLost() const override { return lost_; }

    std::wstring statusLeft() const override;
    std::wstring statusCenter() const override;
    std::wstring statusRight() const override;

    SuggestedAction computeLocalHint() override;
    std::shared_ptr<AIToolSession> createAIToolSession() const override;
    std::string serializeStateForAI() const override;
    std::optional<SuggestedAction> resolveActionCode(const std::string& actionCode) override;
    bool executeActionCode(const std::string& actionCode) override;

private:
    struct Cell {
        bool hasMine = false;
        bool revealed = false;
        bool flagged = false;
        bool questioned = false;
        bool exploded = false;
        uint8_t adjMines = 0;
    };

    struct State {
        std::vector<Cell> cells;
        bool minesPlaced = false;
        int revealedCount = 0;
        int flagCount = 0;
    };

    int rows_ = 9;
    int cols_ = 9;
    int totalMines_ = 10;
    int mode_ = 0; // 0=Beg, 1=Int, 2=Exp, 3=Custom

    State state_{};
    State initialMinesState_{};
    std::vector<State> undoStack_;
    bool won_ = false;
    bool lost_ = false;
    float elapsedSec_ = 0.0f;

    // Layout
    float viewW_ = 900.0f;
    float viewH_ = 640.0f;
    float cellSize_ = 36.0f;
    float boardX_ = 100.0f;
    float boardY_ = 96.0f;
    float headerH_ = 64.0f;

    // Hover / Chord preview
    int hoverR_ = -1;
    int hoverC_ = -1;
    bool chording_ = false;
    bool leftHeld_ = false;
    bool rightHeld_ = false;

    std::vector<CelebrationParticle> particles_;

    // Cached Minesweeper tile sprites (re-generated only when cellSize_ changes)
    int cachedCellPx_ = 0;
    render::Sprite sprClosed_, sprHover_, sprFlag_, sprFlagHover_, sprQuest_;
    render::Sprite sprOpenEmpty_, sprMine_, sprExploded_, sprWrongFlag_;
    std::array<render::Sprite, 9> sprNum_;
    void ensureTileSprites(int sz);

    int idx(int r, int c) const noexcept { return r * cols_ + c; }
    bool inBounds(int r, int c) const noexcept { return r >= 0 && r < rows_ && c >= 0 && c < cols_; }
    RectF cellRect(int r, int c) const noexcept;
    bool hitTestCell(float x, float y, int& outR, int& outC) const noexcept;

    void pushUndo();
    void placeMinesAvoiding(int safeR, int safeC);
    void revealCell(int r, int c, bool recordUndo = true);
    void toggleFlag(int r, int c);
    void chordCell(int r, int c);
    void checkWin();
    void spawnCelebration();

    struct Deductions {
        std::vector<std::pair<int, int>> safeCells;
        std::vector<std::pair<int, int>> mineCells;
        std::pair<int, int> bestGuess = { -1, -1 };
        float bestGuessMineProb = 1.0f;
        std::wstring reason;
    };
    Deductions runConstraintSolver() const;
};

} // namespace w7
