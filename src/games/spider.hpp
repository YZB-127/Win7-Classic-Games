#pragma once

#include "games/game_base.hpp"
#include "common/card_renderer.hpp"
#include <array>
#include <vector>

namespace w7 {

class SpiderGame : public IGame {
public:
    SpiderGame();

    GameKind kind() const override { return GameKind::Spider; }
    std::wstring displayName() const override { return L"蜘蛛纸牌 (Spider)"; }

    void newGame() override;
    void restartDeal() override;
    bool canUndo() const override { return !undoStack_.empty(); }
    void undo() override;

    std::vector<std::wstring> modeNames() const override {
        return { L"初级 - 单花色 (♠)", L"中级 - 双花色 (♠♥)", L"高级 - 四花色 (♠♥♣♦)" };
    }
    int currentMode() const override { return difficulty_; }
    void setMode(int modeIndex) override;

    void updateLayout(float width, float height) override;
    void render(HDC hdc, float width, float height, float animTime) override;
    void onTick(float dt) override;
    bool isAnimating() const override { return dragging_ || !flights_.empty() || visualHint_.active || won_ || noticeTimer_ > 0.0f; }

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
        std::array<std::vector<Card>, 10> tableau;
        std::vector<std::vector<Card>> stockDeals; // up to 5 deals of 10 cards
        std::vector<Suit> completedSuits;          // up to 8 completed K->A runs
        int score = 500;
        int moves = 0;
    };

    State state_{};
    State initialDeal_{};
    std::vector<State> undoStack_;
    int difficulty_ = 0; // 0=1 suit, 1=2 suits, 2=4 suits
    bool won_ = false;
    bool started_ = false;
    float elapsedSec_ = 0.0f;
    std::wstring noticeMsg_;
    float noticeTimer_ = 0.0f;

    // Layout
    float viewW_ = 1000.0f;
    float viewH_ = 700.0f;
    float cardW_ = 78.0f;
    float cardH_ = 110.0f;
    float gapX_ = 10.0f;
    float marginX_ = 18.0f;
    float topY_ = 18.0f;

    // Interaction
    int selCol_ = -1;
    int selIdx_ = -1;
    bool dragging_ = false;
    int dragCol_ = -1;
    int dragIdx_ = -1;
    std::vector<Card> dragCards_;
    float dragOffsetX_ = 0.0f;
    float dragOffsetY_ = 0.0f;
    float dragMouseX_ = 0.0f;
    float dragMouseY_ = 0.0f;
    float dragStartX_ = 0.0f;
    float dragStartY_ = 0.0f;

    struct ActiveFlight {
        render::FlyingCardAnim anim;
        int dstCol = -1;
        int dstIdx = -1;
    };
    std::vector<ActiveFlight> flights_;
    std::vector<CelebrationParticle> particles_;
    bool isCardInFlight(int col, int idx) const;
    void addFlight(const Card& c, const RectF& from, int dstCol, int dstIdx, float duration = 0.16f);

    void pushUndo();
    bool isDraggableRun(int col, int startIdx) const;
    bool canDropOn(const Card& bottomMoving, int dstCol) const;
    bool moveRun(int srcCol, int startIdx, int dstCol);
    bool dealFromStock();
    void checkAndRemoveCompletedRun(int col);
    void spawnCelebration();
    std::vector<SuggestedAction> enumerateLegalMoves() const;

    RectF tableauSlotRect(int col) const;
    RectF tableauCardRect(int col, int idx) const;
    RectF stockRect(int dealIdx = -1) const;
    RectF completedRect(int idx) const;
    float colFaceDownDy(int col) const;
    float colFaceUpDy(int col) const;
};

} // namespace w7
