#pragma once

#include "games/game_base.hpp"
#include "common/card_renderer.hpp"
#include <array>
#include <vector>
#include <optional>

namespace w7 {

class FreeCellGame : public IGame {
public:
    FreeCellGame();

    GameKind kind() const override { return GameKind::FreeCell; }
    std::wstring displayName() const override { return L"空当接龙 (FreeCell)"; }

    void newGame() override;
    void newGameWithSeed(int dealNumber);
    int dealNumber() const { return dealNumber_; }

    void restartDeal() override;
    bool canUndo() const override { return !undoStack_.empty(); }
    void undo() override;

    std::vector<std::wstring> modeNames() const override {
        return { L"随机牌局", L"经典第 #1 局", L"经典第 #617 局" };
    }
    int currentMode() const override { return mode_; }
    void setMode(int modeIndex) override;

    void updateLayout(float width, float height) override;
    void render(HDC hdc, float width, float height, float animTime) override;
    void onTick(float dt) override;
    bool isAnimating() const override { return dragging_ || !flights_.empty() || visualHint_.active || won_; }

    bool onMouseDown(float x, float y, bool leftButton, bool rightButton) override;
    bool onMouseMove(float x, float y, bool leftDown, bool rightDown) override;
    bool onMouseUp(float x, float y, bool leftButton, bool rightButton) override;
    bool onDoubleClick(float x, float y) override;

    bool isWon() const override { return won_; }

    std::wstring statusLeft() const override;
    std::wstring statusCenter() const override;
    std::wstring statusRight() const override;

    SuggestedAction computeLocalHint() override;
    std::shared_ptr<AIToolSession> createAIToolSession() const override;
    std::string serializeStateForAI() const override;
    std::optional<SuggestedAction> resolveActionCode(const std::string& actionCode) override;
    bool executeActionCode(const std::string& actionCode) override;

private:
    struct State {
        std::array<std::optional<Card>, 4> freeCells;
        std::array<std::vector<Card>, 4> foundations;
        std::array<std::vector<Card>, 8> cascades;
        int moves = 0;
    };

    enum class Zone { None, FreeCell, Foundation, Cascade };
    struct Selection {
        Zone zone = Zone::None;
        int idx = -1;
        int cardIdx = -1;
    };

    State state_{};
    State initialDeal_{};
    std::vector<State> undoStack_;
    int dealNumber_ = 1;
    int mode_ = 0;
    bool won_ = false;
    bool started_ = false;
    float elapsedSec_ = 0.0f;

    // Layout
    float viewW_ = 1000.0f;
    float viewH_ = 700.0f;
    float cardW_ = 88.0f;
    float cardH_ = 122.0f;
    float gapX_ = 12.0f;
    float marginX_ = 24.0f;
    float topY_ = 18.0f;
    float cascadeY_ = 166.0f;

    // Interaction
    Selection selected_{};
    bool dragging_ = false;
    Selection dragSrc_{};
    std::vector<Card> dragCards_;
    float dragOffsetX_ = 0.0f;
    float dragOffsetY_ = 0.0f;
    float dragMouseX_ = 0.0f;
    float dragMouseY_ = 0.0f;
    float dragStartX_ = 0.0f;
    float dragStartY_ = 0.0f;

    struct ActiveFlight {
        render::FlyingCardAnim anim;
        Zone dstZone = Zone::None;
        int dstIdx = -1;
        int dstCardIdx = -1;
    };
    std::vector<ActiveFlight> flights_;
    std::vector<CelebrationParticle> particles_;
    bool isCardInFlight(Zone z, int idx, int cIdx) const;
    void addFlight(const Card& c, const RectF& from, Zone dstZone, int dstIdx, int dstCardIdx, float duration = 0.15f);

    void pushUndo();
    void checkWin();
    void spawnCelebration();
    bool isValidSequence(int col, int startIdx) const;
    int maxMovableCount(int targetEmptyCascade) const;
    bool canPlaceOnFoundation(const Card& c, int fIdx) const;
    bool canPlaceOnCascade(const Card& c, int dstCol) const;
    bool isSafeToAutoFoundation(const Card& c) const;
    void performAutoSafeFoundations();
    bool tryMoveSelectionTo(Zone dstZone, int dstIdx);
    std::vector<SuggestedAction> enumerateLegalMoves() const;

    RectF freeCellRect(int idx) const;
    RectF foundationRect(int idx) const;
    RectF cascadeSlotRect(int col) const;
    RectF cascadeCardRect(int col, int cardIdx) const;
    float cascadeDy(int col) const;
};

} // namespace w7
