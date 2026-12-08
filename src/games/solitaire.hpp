#pragma once

#include "games/game_base.hpp"
#include "common/card_renderer.hpp"
#include <array>
#include <vector>

namespace w7 {

class SolitaireGame : public IGame {
public:
    SolitaireGame();

    GameKind kind() const override { return GameKind::Solitaire; }
    std::wstring displayName() const override { return L"纸牌 (Klondike)"; }

    void newGame() override;
    void restartDeal() override;
    bool canUndo() const override { return !undoStack_.empty(); }
    void undo() override;

    std::vector<std::wstring> modeNames() const override {
        return { L"翻一张 (Draw 1)", L"翻三张 (Draw 3)" };
    }
    int currentMode() const override { return drawThree_ ? 1 : 0; }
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
    bool canAutoComplete() const override;
    bool stepAutoComplete() override;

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
        std::vector<Card> stock;
        std::vector<Card> waste;
        std::array<std::vector<Card>, 4> foundations;
        std::array<std::vector<Card>, 7> tableau;
        int score = 0;
        int moves = 0;
        int recycleCount = 0;
    };

    enum class PileKind { None, Stock, Waste, Foundation, Tableau };

    struct Selection {
        PileKind kind = PileKind::None;
        int pileIdx = -1;
        int cardIdx = -1;
    };

    State state_{};
    State initialDeal_{};
    std::vector<State> undoStack_;
    bool drawThree_ = false;
    bool won_ = false;
    bool started_ = false;
    float elapsedSec_ = 0.0f;

    // Layout metrics
    float viewW_ = 1000.0f;
    float viewH_ = 700.0f;
    float cardW_ = 92.0f;
    float cardH_ = 130.0f;
    float gapX_ = 18.0f;
    float marginX_ = 28.0f;
    float topY_ = 22.0f;
    float tableauY_ = 178.0f;

    // Interaction state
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
        PileKind dstKind = PileKind::None;
        int dstPile = -1;
        int dstIdx = -1;
    };
    std::vector<ActiveFlight> flights_;
    std::vector<CelebrationParticle> particles_;
    bool isCardInFlight(PileKind k, int pile, int idx) const;
    void addFlight(const Card& c, const RectF& from, PileKind dstKind, int dstPile, int dstIdx, float duration = 0.16f);

    void pushUndo();
    void checkWin();
    void spawnCelebration();
    bool canPlaceOnFoundation(const Card& c, int fIdx) const;
    bool canPlaceOnTableau(const Card& c, int tIdx) const;
    void drawFromStock();
    bool tryMoveSelectionTo(PileKind dstKind, int dstIdx);
    bool autoMoveToFoundationFrom(PileKind srcKind, int srcIdx);
    bool autoMoveAllSafeToFoundation();
    std::vector<SuggestedAction> enumerateLegalMoves() const;

    RectF stockRect() const;
    RectF wasteRect(int visibleOffset = 0) const;
    RectF foundationRect(int idx) const;
    RectF tableauSlotRect(int col) const;
    RectF tableauCardRect(int col, int cardIdx) const;
    float tableauFaceDownDy(int col) const;
    float tableauFaceUpDy(int col) const;
};

} // namespace w7
