#include "games/solitaire.hpp"
#include "common/card_renderer.hpp"
#include "common/json_util.hpp"

#include <random>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <unordered_set>

namespace w7 {

SolitaireGame::SolitaireGame() {
    newGame();
}

void SolitaireGame::setMode(int modeIndex) {
    bool wantThree = (modeIndex == 1);
    if (wantThree != drawThree_) {
        drawThree_ = wantThree;
        newGame();
    }
}

void SolitaireGame::newGame() {
    std::vector<Card> deck;
    deck.reserve(52);
    for (int s = 0; s < 4; ++s) {
        for (uint8_t r = 1; r <= 13; ++r) {
            deck.push_back(Card{ static_cast<Suit>(s), r, false });
        }
    }
    std::random_device rd;
    std::mt19937 rng(rd());
    std::shuffle(deck.begin(), deck.end(), rng);

    state_ = {};
    size_t idx = 0;
    for (int col = 0; col < 7; ++col) {
        for (int row = 0; row <= col; ++row) {
            Card c = deck[idx++];
            c.faceUp = (row == col);
            state_.tableau[col].push_back(c);
        }
    }
    while (idx < deck.size()) {
        Card c = deck[idx++];
        c.faceUp = false;
        state_.stock.push_back(c);
    }

    initialDeal_ = state_;
    undoStack_.clear();
    selected_ = {};
    dragging_ = false;
    dragCards_.clear();
    won_ = false;
    started_ = false;
    elapsedSec_ = 0.0f;
    particles_.clear();
    flights_.clear();
    clearVisualHint();
}

void SolitaireGame::restartDeal() {
    state_ = initialDeal_;
    undoStack_.clear();
    selected_ = {};
    dragging_ = false;
    dragCards_.clear();
    won_ = false;
    started_ = false;
    elapsedSec_ = 0.0f;
    particles_.clear();
    flights_.clear();
    clearVisualHint();
}

bool SolitaireGame::isCardInFlight(PileKind k, int pile, int idx) const {
    for (const auto& f : flights_) {
        if (f.dstKind == k && f.dstPile == pile && f.dstIdx == idx) return true;
    }
    return false;
}

void SolitaireGame::addFlight(const Card& c, const RectF& from, PileKind dstKind, int dstPile, int dstIdx, float duration) {
    RectF to{};
    if (dstKind == PileKind::Waste) {
        int total = static_cast<int>(state_.waste.size());
        int showCount = drawThree_ ? std::min(3, total) : 1;
        int visOff = std::clamp(dstIdx - (total - showCount), 0, 2);
        to = wasteRect(visOff);
    } else if (dstKind == PileKind::Foundation) {
        to = foundationRect(dstPile);
    } else if (dstKind == PileKind::Tableau) {
        to = tableauCardRect(dstPile, dstIdx);
    } else {
        return;
    }
    ActiveFlight af;
    af.anim = { c, from, to, 0.0f, duration };
    af.dstKind = dstKind;
    af.dstPile = dstPile;
    af.dstIdx = dstIdx;
    flights_.push_back(af);
}

void SolitaireGame::pushUndo() {
    undoStack_.push_back(state_);
    if (undoStack_.size() > 300) {
        undoStack_.erase(undoStack_.begin());
    }
    started_ = true;
    clearVisualHint();
}

void SolitaireGame::undo() {
    if (undoStack_.empty()) return;
    state_ = undoStack_.back();
    undoStack_.pop_back();
    selected_ = {};
    dragging_ = false;
    dragCards_.clear();
    flights_.clear();
    won_ = false;
    clearVisualHint();
}

void SolitaireGame::updateLayout(float width, float height) {
    viewW_ = std::max(420.0f, width);
    viewH_ = std::max(320.0f, height);

    float availW = viewW_ - 36.0f;
    float availH = viewH_ - 36.0f;
    gapX_ = std::clamp(availW * 0.018f, 10.0f, 28.0f);
    float maxByW = (availW - 6.0f * gapX_) / 7.0f;
    float maxByH = (availH / 3.55f) / 1.38f;
    cardW_ = std::clamp(std::min(maxByW, maxByH) * zoom_, 72.0f, 235.0f);
    cardH_ = cardW_ * 1.38f;
    float totalW = 7.0f * cardW_ + 6.0f * gapX_;
    if (totalW > availW) {
        cardW_ = std::max(64.0f, (availW - 6.0f * gapX_) / 7.0f);
        cardH_ = cardW_ * 1.38f;
        totalW = 7.0f * cardW_ + 6.0f * gapX_;
    }
    marginX_ = (viewW_ - totalW) * 0.5f;
    topY_ = std::clamp(viewH_ * 0.022f, 14.0f, 28.0f);
    tableauY_ = topY_ + cardH_ + std::clamp(viewH_ * 0.028f, 18.0f, 34.0f);
}

RectF SolitaireGame::stockRect() const {
    return { marginX_, topY_, cardW_, cardH_ };
}

RectF SolitaireGame::wasteRect(int visibleOffset) const {
    float x = marginX_ + cardW_ + gapX_ + visibleOffset * std::min(24.0f, cardW_ * 0.25f);
    return { x, topY_, cardW_, cardH_ };
}

RectF SolitaireGame::foundationRect(int idx) const {
    float x = marginX_ + (3 + idx) * (cardW_ + gapX_);
    return { x, topY_, cardW_, cardH_ };
}

RectF SolitaireGame::tableauSlotRect(int col) const {
    float x = marginX_ + col * (cardW_ + gapX_);
    return { x, tableauY_, cardW_, cardH_ };
}

float SolitaireGame::tableauFaceDownDy(int col) const {
    const auto& pile = state_.tableau[col];
    int nDown = 0, nUp = 0;
    for (const auto& c : pile) (c.faceUp ? nUp : nDown)++;
    float maxH = std::max(140.0f, viewH_ - tableauY_ - cardH_ - 18.0f);
    float idealDown = std::min(22.0f, cardH_ * 0.115f);
    float idealUp = std::min(46.0f, cardH_ * 0.255f);
    float needed = nDown * idealDown + std::max(0, nUp - 1) * idealUp;
    if (needed > maxH && needed > 1.0f) {
        return std::max(7.0f, idealDown * (maxH / needed));
    }
    return idealDown;
}

float SolitaireGame::tableauFaceUpDy(int col) const {
    const auto& pile = state_.tableau[col];
    int nDown = 0, nUp = 0;
    for (const auto& c : pile) (c.faceUp ? nUp : nDown)++;
    float maxH = std::max(140.0f, viewH_ - tableauY_ - cardH_ - 18.0f);
    float idealDown = std::min(22.0f, cardH_ * 0.115f);
    float idealUp = std::min(46.0f, cardH_ * 0.255f);
    float needed = nDown * idealDown + std::max(0, nUp - 1) * idealUp;
    if (needed > maxH && needed > 1.0f) {
        return std::max(18.0f, idealUp * (maxH / needed));
    }
    return idealUp;
}

RectF SolitaireGame::tableauCardRect(int col, int cardIdx) const {
    float x = marginX_ + col * (cardW_ + gapX_);
    float y = tableauY_;
    float dDown = tableauFaceDownDy(col);
    float dUp = tableauFaceUpDy(col);
    const auto& pile = state_.tableau[col];
    for (int i = 0; i < cardIdx && i < static_cast<int>(pile.size()); ++i) {
        y += pile[i].faceUp ? dUp : dDown;
    }
    return { x, y, cardW_, cardH_ };
}

bool SolitaireGame::canPlaceOnFoundation(const Card& c, int fIdx) const {
    const auto& f = state_.foundations[fIdx];
    if (f.empty()) return c.rank == 1;
    return f.back().suit == c.suit && c.rank == f.back().rank + 1;
}

bool SolitaireGame::canPlaceOnTableau(const Card& c, int tIdx) const {
    const auto& t = state_.tableau[tIdx];
    if (t.empty()) return c.rank == 13;
    const Card& top = t.back();
    return top.faceUp && !top.sameColor(c) && top.rank == c.rank + 1;
}

void SolitaireGame::drawFromStock() {
    pushUndo();
    selected_ = {};
    if (!state_.stock.empty()) {
        int n = drawThree_ ? std::min(3, static_cast<int>(state_.stock.size())) : 1;
        RectF fromStock = stockRect();
        for (int i = 0; i < n; ++i) {
            Card c = state_.stock.back();
            state_.stock.pop_back();
            c.faceUp = true;
            state_.waste.push_back(c);
            addFlight(c, fromStock, PileKind::Waste, 0, static_cast<int>(state_.waste.size()) - 1, 0.14f + i * 0.03f);
        }
        state_.moves++;
    } else if (!state_.waste.empty()) {
        while (!state_.waste.empty()) {
            Card c = state_.waste.back();
            state_.waste.pop_back();
            c.faceUp = false;
            state_.stock.push_back(c);
        }
        state_.recycleCount++;
        state_.moves++;
        if (!drawThree_ && state_.recycleCount >= 1) {
            state_.score = std::max(0, state_.score - 100);
        } else if (drawThree_ && state_.recycleCount >= 4) {
            state_.score = std::max(0, state_.score - 20);
        }
    } else {
        undoStack_.pop_back();
    }
}

bool SolitaireGame::tryMoveSelectionTo(PileKind dstKind, int dstIdx) {
    if (selected_.kind == PileKind::None) return false;
    if (selected_.kind == dstKind && selected_.pileIdx == dstIdx) return false;

    std::vector<Card> moving;
    std::vector<RectF> srcRects;
    if (selected_.kind == PileKind::Waste) {
        if (state_.waste.empty()) return false;
        moving.push_back(state_.waste.back());
        int vis = drawThree_ ? std::min(3, static_cast<int>(state_.waste.size())) : 1;
        srcRects.push_back(wasteRect(vis - 1));
    } else if (selected_.kind == PileKind::Foundation) {
        auto& f = state_.foundations[selected_.pileIdx];
        if (f.empty()) return false;
        moving.push_back(f.back());
        srcRects.push_back(foundationRect(selected_.pileIdx));
    } else if (selected_.kind == PileKind::Tableau) {
        auto& t = state_.tableau[selected_.pileIdx];
        if (selected_.cardIdx < 0 || selected_.cardIdx >= static_cast<int>(t.size())) return false;
        if (!t[selected_.cardIdx].faceUp) return false;
        for (int i = selected_.cardIdx; i < static_cast<int>(t.size()); ++i) {
            moving.push_back(t[i]);
            srcRects.push_back(tableauCardRect(selected_.pileIdx, i));
        }
    } else {
        return false;
    }

    if (dstKind == PileKind::Foundation) {
        if (moving.size() != 1) return false;
        if (!canPlaceOnFoundation(moving[0], dstIdx)) return false;

        pushUndo();
        if (selected_.kind == PileKind::Waste) {
            state_.waste.pop_back();
            state_.score += 10;
        } else if (selected_.kind == PileKind::Tableau) {
            auto& t = state_.tableau[selected_.pileIdx];
            t.pop_back();
            if (!t.empty() && !t.back().faceUp) {
                t.back().faceUp = true;
                state_.score += 5;
            }
            state_.score += 10;
        } else if (selected_.kind == PileKind::Foundation) {
            state_.foundations[selected_.pileIdx].pop_back();
        }
        state_.foundations[dstIdx].push_back(moving[0]);
        addFlight(moving[0], srcRects[0], PileKind::Foundation, dstIdx,
                  static_cast<int>(state_.foundations[dstIdx].size()) - 1, 0.16f);
        state_.moves++;
        selected_ = {};
        checkWin();
        return true;
    }

    if (dstKind == PileKind::Tableau) {
        if (!canPlaceOnTableau(moving[0], dstIdx)) return false;

        pushUndo();
        if (selected_.kind == PileKind::Waste) {
            state_.waste.pop_back();
            state_.score += 5;
        } else if (selected_.kind == PileKind::Foundation) {
            state_.foundations[selected_.pileIdx].pop_back();
            state_.score = std::max(0, state_.score - 15);
        } else if (selected_.kind == PileKind::Tableau) {
            auto& src = state_.tableau[selected_.pileIdx];
            src.erase(src.begin() + selected_.cardIdx, src.end());
            if (!src.empty() && !src.back().faceUp) {
                src.back().faceUp = true;
                state_.score += 5;
            }
        }
        auto& dst = state_.tableau[dstIdx];
        int baseIdx = static_cast<int>(dst.size());
        dst.insert(dst.end(), moving.begin(), moving.end());
        for (size_t i = 0; i < moving.size(); ++i) {
            addFlight(moving[i], srcRects[i], PileKind::Tableau, dstIdx, baseIdx + static_cast<int>(i), 0.15f);
        }
        state_.moves++;
        selected_ = {};
        checkWin();
        return true;
    }

    return false;
}

bool SolitaireGame::autoMoveToFoundationFrom(PileKind srcKind, int srcIdx) {
    Card c{};
    if (srcKind == PileKind::Waste) {
        if (state_.waste.empty()) return false;
        c = state_.waste.back();
    } else if (srcKind == PileKind::Tableau) {
        const auto& t = state_.tableau[srcIdx];
        if (t.empty() || !t.back().faceUp) return false;
        c = t.back();
    } else {
        return false;
    }

    for (int f = 0; f < 4; ++f) {
        if (canPlaceOnFoundation(c, f)) {
            selected_ = { srcKind, srcIdx, srcKind == PileKind::Tableau ? static_cast<int>(state_.tableau[srcIdx].size()) - 1 : 0 };
            return tryMoveSelectionTo(PileKind::Foundation, f);
        }
    }
    return false;
}

bool SolitaireGame::autoMoveAllSafeToFoundation() {
    bool movedAny = false;
    bool progress = true;
    while (progress) {
        progress = false;
        if (autoMoveToFoundationFrom(PileKind::Waste, 0)) {
            movedAny = true;
            progress = true;
            continue;
        }
        for (int col = 0; col < 7; ++col) {
            if (autoMoveToFoundationFrom(PileKind::Tableau, col)) {
                movedAny = true;
                progress = true;
                break;
            }
        }
    }
    return movedAny;
}

bool SolitaireGame::canAutoComplete() const {
    if (won_) return false;
    if (!state_.stock.empty() || !state_.waste.empty()) return false;
    for (int col = 0; col < 7; ++col) {
        for (const auto& c : state_.tableau[col]) {
            if (!c.faceUp) return false;
        }
    }
    return true;
}

bool SolitaireGame::stepAutoComplete() {
    if (!canAutoComplete()) return false;
    for (int col = 0; col < 7; ++col) {
        if (autoMoveToFoundationFrom(PileKind::Tableau, col)) return true;
    }
    return false;
}

void SolitaireGame::checkWin() {
    int total = 0;
    for (const auto& f : state_.foundations) total += static_cast<int>(f.size());
    if (total == 52 && !won_) {
        won_ = true;
        spawnCelebration();
    }
}

void SolitaireGame::spawnCelebration() {
    particles_.clear();
    std::mt19937 rng(42);
    std::uniform_real_distribution<float> vx(-260.0f, 260.0f);
    std::uniform_real_distribution<float> vy(-420.0f, -180.0f);
    for (int f = 0; f < 4; ++f) {
        RectF fr = foundationRect(f);
        for (int k = 0; k < 6; ++k) {
            CelebrationParticle p;
            p.x = fr.centerX();
            p.y = fr.centerY();
            p.vx = vx(rng);
            p.vy = vy(rng);
            p.isCard = true;
            p.card = Card{ static_cast<Suit>(f), static_cast<uint8_t>(13 - k), true };
            particles_.push_back(p);
        }
    }
}

void SolitaireGame::onTick(float dt) {
    if (started_ && !won_) {
        elapsedSec_ += dt;
    }
    for (auto& f : flights_) {
        f.anim.elapsed += dt;
    }
    std::erase_if(flights_, [](const ActiveFlight& f) { return f.anim.finished(); });

    if (won_) {
        for (auto& p : particles_) {
            p.vy += 680.0f * dt;
            p.x += p.vx * dt;
            p.y += p.vy * dt;
            if (p.y > viewH_ - 45.0f) {
                p.y = viewH_ - 45.0f;
                p.vy = -std::abs(p.vy) * 0.78f;
            }
            if (p.x < 32.0f || p.x > viewW_ - 32.0f) {
                p.vx = -p.vx;
            }
        }
    }
}

bool SolitaireGame::onMouseDown(float x, float y, bool leftButton, bool rightButton) {
    if (won_) return false;
    clearVisualHint();

    if (rightButton) {
        selected_ = {};
        return autoMoveAllSafeToFoundation();
    }
    if (!leftButton) return false;

    // 1. Stock click
    if (stockRect().contains(x, y)) {
        drawFromStock();
        return true;
    }

    // 2. Check Waste top card
    if (!state_.waste.empty()) {
        int vis = drawThree_ ? std::min(3, static_cast<int>(state_.waste.size())) : 1;
        RectF wr = wasteRect(vis - 1);
        if (wr.contains(x, y)) {
            selected_ = { PileKind::Waste, 0, static_cast<int>(state_.waste.size()) - 1 };
            dragging_ = true;
            dragSrc_ = selected_;
            dragCards_ = { state_.waste.back() };
            dragOffsetX_ = x - wr.x;
            dragOffsetY_ = y - wr.y;
            dragMouseX_ = dragStartX_ = x;
            dragMouseY_ = dragStartY_ = y;
            return true;
        }
    }

    // 3. Check Foundations
    for (int f = 0; f < 4; ++f) {
        RectF fr = foundationRect(f);
        if (fr.contains(x, y)) {
            if (selected_.kind != PileKind::None && tryMoveSelectionTo(PileKind::Foundation, f)) {
                return true;
            }
            if (!state_.foundations[f].empty()) {
                selected_ = { PileKind::Foundation, f, static_cast<int>(state_.foundations[f].size()) - 1 };
                dragging_ = true;
                dragSrc_ = selected_;
                dragCards_ = { state_.foundations[f].back() };
                dragOffsetX_ = x - fr.x;
                dragOffsetY_ = y - fr.y;
                dragMouseX_ = dragStartX_ = x;
                dragMouseY_ = dragStartY_ = y;
                return true;
            }
            selected_ = {};
            return true;
        }
    }

    // 4. Check Tableau columns (top-down hit testing)
    for (int col = 0; col < 7; ++col) {
        const auto& pile = state_.tableau[col];
        if (pile.empty()) {
            if (tableauSlotRect(col).contains(x, y)) {
                if (selected_.kind != PileKind::None) {
                    tryMoveSelectionTo(PileKind::Tableau, col);
                }
                return true;
            }
            continue;
        }
        for (int i = static_cast<int>(pile.size()) - 1; i >= 0; --i) {
            RectF cr = tableauCardRect(col, i);
            if (cr.contains(x, y)) {
                if (!pile[i].faceUp) {
                    selected_ = {};
                    return true;
                }
                // Click-to-move if another pile was already selected
                if (selected_.kind != PileKind::None &&
                    !(selected_.kind == PileKind::Tableau && selected_.pileIdx == col)) {
                    if (tryMoveSelectionTo(PileKind::Tableau, col)) {
                        return true;
                    }
                }
                selected_ = { PileKind::Tableau, col, i };
                dragging_ = true;
                dragSrc_ = selected_;
                dragCards_.assign(pile.begin() + i, pile.end());
                dragOffsetX_ = x - cr.x;
                dragOffsetY_ = y - cr.y;
                dragMouseX_ = dragStartX_ = x;
                dragMouseY_ = dragStartY_ = y;
                return true;
            }
        }
    }

    selected_ = {};
    return true;
}

bool SolitaireGame::onMouseMove(float x, float y, bool leftDown, bool /*rightDown*/) {
    if (dragging_ && leftDown) {
        dragMouseX_ = x;
        dragMouseY_ = y;
        return true;
    }
    return false;
}

bool SolitaireGame::onMouseUp(float x, float y, bool leftButton, bool /*rightButton*/) {
    if (!leftButton || !dragging_) return false;
    dragging_ = false;
    dragCards_.clear();

    float dist = std::hypot(x - dragStartX_, y - dragStartY_);
    if (dist < 6.0f) {
        // Keep selection active for click-to-move
        return true;
    }

    // Find best overlapping target (foundation or tableau)
    RectF dropRect{ x - dragOffsetX_, y - dragOffsetY_, cardW_, cardH_ };
    auto overlapArea = [](const RectF& a, const RectF& b) -> float {
        float ox = std::max(0.0f, std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x));
        float oy = std::max(0.0f, std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y));
        return ox * oy;
    };

    float bestArea = 0.0f;
    PileKind bestKind = PileKind::None;
    int bestIdx = -1;

    for (int f = 0; f < 4; ++f) {
        float a = overlapArea(dropRect, foundationRect(f));
        if (a > bestArea) {
            bestArea = a;
            bestKind = PileKind::Foundation;
            bestIdx = f;
        }
    }
    for (int col = 0; col < 7; ++col) {
        RectF target = state_.tableau[col].empty()
                           ? tableauSlotRect(col)
                           : tableauCardRect(col, static_cast<int>(state_.tableau[col].size()) - 1);
        float a = overlapArea(dropRect, target);
        if (a > bestArea) {
            bestArea = a;
            bestKind = PileKind::Tableau;
            bestIdx = col;
        }
    }

    selected_ = dragSrc_;
    if (bestKind != PileKind::None && bestArea > 200.0f) {
        size_t beforeFlights = flights_.size();
        if (!tryMoveSelectionTo(bestKind, bestIdx)) {
            selected_ = {};
        } else {
            // Re-anchor newly created flights from the user's actual drop position for zero-snap landing!
            float dy = std::min(28.0f, cardH_ * 0.22f);
            for (size_t i = beforeFlights; i < flights_.size(); ++i) {
                flights_[i].anim.from = { dropRect.x, dropRect.y + (i - beforeFlights) * dy, cardW_, cardH_ };
                flights_[i].anim.duration = 0.09f;
            }
        }
    } else {
        selected_ = {};
    }
    return true;
}

bool SolitaireGame::onDoubleClick(float x, float y) {
    if (won_) return false;
    clearVisualHint();

    if (!state_.waste.empty()) {
        int vis = drawThree_ ? std::min(3, static_cast<int>(state_.waste.size())) : 1;
        if (wasteRect(vis - 1).contains(x, y)) {
            return autoMoveToFoundationFrom(PileKind::Waste, 0);
        }
    }
    for (int col = 0; col < 7; ++col) {
        const auto& pile = state_.tableau[col];
        if (!pile.empty()) {
            RectF cr = tableauCardRect(col, static_cast<int>(pile.size()) - 1);
            if (cr.contains(x, y)) {
                return autoMoveToFoundationFrom(PileKind::Tableau, col);
            }
        }
    }
    return false;
}

void SolitaireGame::render(HDC hdc, float width, float height, float animTime) {
    updateLayout(width, height);
    render::drawGreenFeltBackground(hdc, width, height);

    // 1. Draw empty slot outlines in one tiny scoped GDI+ pass
    {
        Gdiplus::Graphics g(hdc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        if (state_.stock.empty()) {
            render::drawEmptySlot(g, stockRect(), L"", false, !state_.waste.empty());
        }
        if (state_.waste.empty()) {
            render::drawEmptySlot(g, wasteRect(0));
        }
        const wchar_t* fMarks[4] = { L"\u2660", L"\u2665", L"\u2663", L"\u2666" };
        for (int f = 0; f < 4; ++f) {
            const auto& pile = state_.foundations[f];
            bool topHidden = !pile.empty() && ((dragging_ && dragSrc_.kind == PileKind::Foundation && dragSrc_.pileIdx == f) ||
                                               isCardInFlight(PileKind::Foundation, f, static_cast<int>(pile.size()) - 1));
            if (pile.empty() || (topHidden && pile.size() == 1)) {
                render::drawEmptySlot(g, foundationRect(f), fMarks[f]);
            }
        }
        for (int col = 0; col < 7; ++col) {
            if (state_.tableau[col].empty()) {
                render::drawEmptySlot(g, tableauSlotRect(col), L"K");
            }
        }
    }

    // 2. Ultra-fast cached AlphaBlend card rendering (sub-millisecond!)
    if (!state_.stock.empty()) {
        int layers = std::min(3, static_cast<int>(state_.stock.size() + 7) / 8);
        for (int i = layers - 1; i >= 0; --i) {
            RectF sr = stockRect();
            sr.x -= i * 1.8f;
            sr.y -= i * 1.4f;
            render::drawCardCached(hdc, state_.stock.back(), sr);
        }
    }

    if (!state_.waste.empty()) {
        int total = static_cast<int>(state_.waste.size());
        int showCount = drawThree_ ? std::min(3, total) : 1;
        int startIdx = total - showCount;
        for (int i = 0; i < showCount; ++i) {
            int idx = startIdx + i;
            if (dragging_ && dragSrc_.kind == PileKind::Waste && idx == total - 1) continue;
            if (isCardInFlight(PileKind::Waste, 0, idx)) continue;
            bool sel = (!dragging_ && selected_.kind == PileKind::Waste && idx == total - 1);
            render::drawCardCached(hdc, state_.waste[idx], wasteRect(i), sel);
        }
    }

    for (int f = 0; f < 4; ++f) {
        const auto& pile = state_.foundations[f];
        if (pile.empty()) continue;
        int topIdx = static_cast<int>(pile.size()) - 1;
        bool topHidden = (dragging_ && dragSrc_.kind == PileKind::Foundation && dragSrc_.pileIdx == f) ||
                         isCardInFlight(PileKind::Foundation, f, topIdx);
        if (topHidden) {
            if (topIdx > 0) render::drawCardCached(hdc, pile[topIdx - 1], foundationRect(f));
        } else {
            bool sel = (!dragging_ && selected_.kind == PileKind::Foundation && selected_.pileIdx == f);
            render::drawCardCached(hdc, pile.back(), foundationRect(f), sel);
        }
    }

    for (int col = 0; col < 7; ++col) {
        const auto& pile = state_.tableau[col];
        for (int i = 0; i < static_cast<int>(pile.size()); ++i) {
            if (dragging_ && dragSrc_.kind == PileKind::Tableau &&
                dragSrc_.pileIdx == col && i >= dragSrc_.cardIdx) {
                break;
            }
            if (isCardInFlight(PileKind::Tableau, col, i)) continue;
            bool sel = (!dragging_ && selected_.kind == PileKind::Tableau &&
                        selected_.pileIdx == col && i >= selected_.cardIdx);
            render::drawCardCached(hdc, pile[i], tableauCardRect(col, i), sel);
        }
    }

    // Smoothly flying cards on top
    for (const auto& fl : flights_) {
        render::drawCardCached(hdc, fl.anim.card, fl.anim.currentRect(), false, true);
    }

    // Dragging floating stack
    if (dragging_ && !dragCards_.empty()) {
        float dy = std::min(28.0f, cardH_ * 0.22f);
        for (size_t i = 0; i < dragCards_.size(); ++i) {
            RectF cr{ dragMouseX_ - dragOffsetX_, dragMouseY_ - dragOffsetY_ + i * dy, cardW_, cardH_ };
            render::drawCardCached(hdc, dragCards_[i], cr, false, true);
        }
    }

    // 3. Optional hint overlay & victory banner
    if (visualHint_.active) {
        Gdiplus::Graphics g(hdc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        render::drawHintOverlay(g, visualHint_, animTime);
    }

    if (won_) {
        std::wostringstream sub;
        sub << L"得分: " << state_.score << L"   步数: " << state_.moves
            << L"   用时: " << static_cast<int>(elapsedSec_) << L"秒\n点击「新游戏」或按 F2 再来一局！";
        render::drawWinBanner(hdc, width, height, L"恭喜通关 · 纸牌胜利！", sub.str(), particles_);
    }
}

std::wstring SolitaireGame::statusLeft() const {
    return drawThree_ ? L"纸牌 (翻三张)" : L"纸牌 (翻一张)";
}

std::wstring SolitaireGame::statusCenter() const {
    std::wostringstream oss;
    oss << L"得分: " << state_.score << L"   步数: " << state_.moves
        << L"   牌堆余牌: " << state_.stock.size();
    return oss.str();
}

std::wstring SolitaireGame::statusRight() const {
    int sec = static_cast<int>(elapsedSec_);
    std::wostringstream oss;
    oss << L"时间: " << std::setw(2) << std::setfill(L'0') << (sec / 60)
        << L":" << std::setw(2) << std::setfill(L'0') << (sec % 60);
    return oss.str();
}

std::vector<SuggestedAction> SolitaireGame::enumerateLegalMoves() const {
    std::vector<SuggestedAction> list;

    // Priority 1: Tableau top -> Foundation
    for (int col = 0; col < 7; ++col) {
        const auto& pile = state_.tableau[col];
        if (pile.empty()) continue;
        const Card& c = pile.back();
        for (int f = 0; f < 4; ++f) {
            if (canPlaceOnFoundation(c, f)) {
                SuggestedAction a;
                a.valid = true;
                a.actionCode = "T" + std::to_string(col) + "->F" + std::to_string(f);
                a.summary = L"将第 " + std::to_wstring(col + 1) + L" 列的 " + utf8ToWide(c.shortCode()) + L" 收到右上角收集堆";
                a.visual = { true, true, tableauCardRect(col, static_cast<int>(pile.size()) - 1), foundationRect(f), L"收牌至收集堆", false };
                list.push_back(a);
                break;
            }
        }
    }

    // Priority 2: Waste -> Foundation
    if (!state_.waste.empty()) {
        const Card& c = state_.waste.back();
        int vis = drawThree_ ? std::min(3, static_cast<int>(state_.waste.size())) : 1;
        for (int f = 0; f < 4; ++f) {
            if (canPlaceOnFoundation(c, f)) {
                SuggestedAction a;
                a.valid = true;
                a.actionCode = "W->F" + std::to_string(f);
                a.summary = L"将废牌区的 " + utf8ToWide(c.shortCode()) + L" 收到收集堆";
                a.visual = { true, true, wasteRect(vis - 1), foundationRect(f), L"废牌收牌", false };
                list.push_back(a);
                break;
            }
        }
    }

    // Priority 3: Tableau face-up stack -> another Tableau (prefer revealing face-down cards!)
    for (int src = 0; src < 7; ++src) {
        const auto& sp = state_.tableau[src];
        if (sp.empty()) continue;
        // Find first face-up index in column src
        int firstUp = -1;
        for (int i = 0; i < static_cast<int>(sp.size()); ++i) {
            if (sp[i].faceUp) { firstUp = i; break; }
        }
        if (firstUp < 0) continue;

        for (int dst = 0; dst < 7; ++dst) {
            if (src == dst) continue;
            const Card& moving = sp[firstUp];
            if (!canPlaceOnTableau(moving, dst)) continue;
            // Avoid pointless King move from empty-underneath col to empty col
            if (firstUp == 0 && state_.tableau[dst].empty()) continue;

            SuggestedAction a;
            a.valid = true;
            a.actionCode = "T" + std::to_string(src) + ":" + std::to_string(firstUp) + "->T" + std::to_string(dst);
            a.summary = L"将第 " + std::to_wstring(src + 1) + L" 列的 " + utf8ToWide(moving.shortCode()) +
                        L" 移至第 " + std::to_wstring(dst + 1) + L" 列" +
                        (firstUp > 0 ? L"（可翻开暗牌）" : L"（腾出空列）");
            RectF dstRc = state_.tableau[dst].empty()
                              ? tableauSlotRect(dst)
                              : tableauCardRect(dst, static_cast<int>(state_.tableau[dst].size()) - 1);
            a.visual = { true, true, tableauCardRect(src, firstUp), dstRc, L"推荐移动", false };
            list.push_back(a);
        }
    }

    // Priority 4: Waste -> Tableau
    if (!state_.waste.empty()) {
        const Card& c = state_.waste.back();
        int vis = drawThree_ ? std::min(3, static_cast<int>(state_.waste.size())) : 1;
        for (int dst = 0; dst < 7; ++dst) {
            if (canPlaceOnTableau(c, dst)) {
                SuggestedAction a;
                a.valid = true;
                a.actionCode = "W->T" + std::to_string(dst);
                a.summary = L"将废牌区的 " + utf8ToWide(c.shortCode()) + L" 移至第 " + std::to_wstring(dst + 1) + L" 列";
                RectF dstRc = state_.tableau[dst].empty()
                                  ? tableauSlotRect(dst)
                                  : tableauCardRect(dst, static_cast<int>(state_.tableau[dst].size()) - 1);
                a.visual = { true, true, wasteRect(vis - 1), dstRc, L"使用废牌", false };
                list.push_back(a);
            }
        }
    }

    // Priority 5: Draw from stock / recycle
    if (!state_.stock.empty() || !state_.waste.empty()) {
        SuggestedAction a;
        a.valid = true;
        a.actionCode = "DRAW";
        a.summary = state_.stock.empty() ? L"点击左上角重新翻洗废牌堆" : L"点击左上角发牌堆翻新牌";
        a.visual = { true, false, stockRect(), {}, L"翻牌", false };
        list.push_back(a);
    }

    return list;
}

SuggestedAction SolitaireGame::computeLocalHint() {
    auto session = createAIToolSession();
    session->runDeepSolverJson(3000);
    int best = session->bestSolverMoveId();
    if (best >= 0 && best < static_cast<int>(session->legalMoves().size())) {
        return session->legalMoves()[best];
    }
    auto moves = enumerateLegalMoves();
    if (moves.empty()) {
        return { false, "", L"当前没有明显的合法走法，可以尝试撤销(Ctrl+Z)或开新局。", {} };
    }
    return moves.front();
}

std::shared_ptr<AIToolSession> SolitaireGame::createAIToolSession() const {
    class SolitaireToolSession : public AIToolSession {
    public:
        SolitaireGame simGame;
        int bestMoveId = -1;
        std::string bestSummary;

        explicit SolitaireToolSession(const SolitaireGame& src) {
            simGame = src;
            simGame.flights_.clear();
            simGame.undoStack_.clear();
            legalMoves_ = simGame.enumerateLegalMoves();
        }

        static int evalState(const State& st) {
            int score = 0;
            int foundCount = 0;
            for (const auto& f : st.foundations) foundCount += static_cast<int>(f.size());
            score += foundCount * 120;
            int hidden = 0;
            int emptyCols = 0;
            for (const auto& t : st.tableau) {
                if (t.empty()) emptyCols++;
                for (const auto& c : t) if (!c.faceUp) hidden++;
            }
            score -= hidden * 45;
            score += emptyCols * 18;
            score -= static_cast<int>(st.stock.size() + st.waste.size()) * 6;
            score -= st.recycleCount * 22;
            return score;
        }

        static uint64_t hashState(const State& st) {
            uint64_t h = 1469598103934665603ULL;
            auto mix = [&](uint64_t v) { h ^= v; h *= 1099511628211ULL; };
            mix(st.stock.size());
            mix(st.waste.size());
            if (!st.waste.empty()) mix((static_cast<uint64_t>(st.waste.back().suit) << 5) | st.waste.back().rank);
            for (int f = 0; f < 4; ++f) mix(st.foundations[f].size());
            for (int c = 0; c < 7; ++c) {
                mix(0xFF + c);
                for (const auto& card : st.tableau[c]) {
                    mix((static_cast<uint64_t>(card.suit) << 6) | (card.rank << 1) | (card.faceUp ? 1 : 0));
                }
            }
            return h;
        }

        std::string getEngineCodeAndRulesUtf8() const override {
            return
                "=== Win7 纸牌 (Klondike) C++20 底层引擎规则 ===\n"
                "struct State { vector<Card> stock, waste; array<vector<Card>,4> foundations; array<vector<Card>,7> tableau; };\n"
                "bool canPlaceOnFoundation(c, f): f.empty() ? (c.rank==1) : (f.back().suit==c.suit && c.rank==f.back().rank+1);\n"
                "bool canPlaceOnTableau(c, t): t.empty() ? (c.rank==13) : (top.faceUp && !top.sameColor(c) && top.rank==c.rank+1);\n"
                "核心高胜率策略:\n"
                "1. 优先翻开暗牌最多的列（尽量先动隐藏牌多的列，不要只把牌在桌面来回倒腾）；\n"
                "2. A和2立即收上收集堆，更高点数的牌若桌面另一色低一点数还需要压牌则可暂留；\n"
                "3. 只有手头有 K 时腾出空列才最有价值；\n"
                "4. 当桌面无有益走法时及时 DRAW 翻牌堆寻找新资源。";
        }

        std::string getBoardStateJson() const override {
            std::ostringstream oss;
            oss << "{\"game\":\"Solitaire\",\"draw_three\":" << (simGame.drawThree_ ? "true" : "false")
                << ",\"score\":" << simGame.state_.score
                << ",\"moves\":" << simGame.state_.moves
                << ",\"stock_count\":" << simGame.state_.stock.size()
                << ",\"waste_top\":\"" << (simGame.state_.waste.empty() ? "" : simGame.state_.waste.back().shortCode()) << "\""
                << ",\"foundations\":[";
            for (int f = 0; f < 4; ++f) {
                if (f > 0) oss << ",";
                oss << "\"" << (simGame.state_.foundations[f].empty() ? "" : simGame.state_.foundations[f].back().shortCode()) << "\"";
            }
            oss << "],\"tableau\":[";
            for (int c = 0; c < 7; ++c) {
                if (c > 0) oss << ",";
                int hidden = 0;
                for (const auto& cd : simGame.state_.tableau[c]) if (!cd.faceUp) hidden++;
                oss << "{\"col\":" << c << ",\"hidden\":" << hidden << ",\"face_up\":[";
                bool first = true;
                for (size_t i = 0; i < simGame.state_.tableau[c].size(); ++i) {
                    if (!simGame.state_.tableau[c][i].faceUp) continue;
                    if (!first) oss << ",";
                    oss << "{\"idx\":" << i << ",\"card\":\"" << simGame.state_.tableau[c][i].shortCode() << "\"}";
                    first = false;
                }
                oss << "]}";
            }
            oss << "]}";
            return oss.str();
        }

        std::string simulateMovesJson(const std::vector<int>& moveIds) const override {
            SolitaireGame copy = simGame;
            int beforeEval = evalState(copy.state_);
            int executed = 0;
            for (int mid : moveIds) {
                auto moves = copy.enumerateLegalMoves();
                if (mid < 0 || mid >= static_cast<int>(moves.size())) break;
                if (!copy.executeActionCode(moves[mid].actionCode)) break;
                executed++;
            }
            int afterEval = evalState(copy.state_);
            auto nextMoves = copy.enumerateLegalMoves();
            std::ostringstream oss;
            oss << "{\"executed_steps\":" << executed
                << ",\"eval_before\":" << beforeEval
                << ",\"eval_after\":" << afterEval
                << ",\"eval_delta\":" << (afterEval - beforeEval)
                << ",\"won\":" << (copy.isWon() ? "true" : "false")
                << ",\"next_legal_moves\":" << nextMoves.size() << "}";
            return oss.str();
        }

        std::string runDeepSolverJson(int maxNodes) override {
            if (legalMoves_.empty()) {
                bestMoveId = -1;
                bestSummary = "当前无合法动作";
                return "{\"found\":false,\"reason\":\"no_legal_moves\"}";
            }

            struct Node {
                SolitaireGame g;
                int firstMoveId = -1;
                int score = 0;
            };

            std::unordered_set<uint64_t> visited;
            visited.insert(hashState(simGame.state_));

            std::vector<Node> beam;
            int nodesExplored = 0;
            int bestScore = -1000000;
            int bestFirst = 0;

            // Depth 1 expansion over all root legal moves
            for (int i = 0; i < static_cast<int>(legalMoves_.size()); ++i) {
                SolitaireGame next = simGame;
                if (!next.executeActionCode(legalMoves_[i].actionCode)) continue;
                uint64_t h = hashState(next.state_);
                if (!visited.insert(h).second) continue;
                int sc = evalState(next.state_);
                // Extra bonus for direct foundation or flipping face-down card on root move
                if (legalMoves_[i].actionCode.find("->F") != std::string::npos) sc += 35;
                if (next.isWon()) sc += 100000;
                if (sc > bestScore) { bestScore = sc; bestFirst = i; }
                beam.push_back({ std::move(next), i, sc });
                nodesExplored++;
            }

            // Beam search depths 2..5
            for (int depth = 2; depth <= 5 && !beam.empty() && nodesExplored < maxNodes; ++depth) {
                std::sort(beam.begin(), beam.end(), [](const Node& a, const Node& b) { return a.score > b.score; });
                if (beam.size() > 24) beam.resize(24);
                std::vector<Node> nextBeam;
                for (const auto& cur : beam) {
                    if (nodesExplored >= maxNodes) break;
                    auto moves = cur.g.enumerateLegalMoves();
                    for (size_t m = 0; m < std::min<size_t>(moves.size(), 8); ++m) {
                        SolitaireGame nxt = cur.g;
                        if (!nxt.executeActionCode(moves[m].actionCode)) continue;
                        uint64_t h = hashState(nxt.state_);
                        if (!visited.insert(h).second) continue;
                        int sc = evalState(nxt.state_) - depth * 3;
                        if (nxt.isWon()) sc += 100000;
                        if (sc > bestScore) { bestScore = sc; bestFirst = cur.firstMoveId; }
                        nextBeam.push_back({ std::move(nxt), cur.firstMoveId, sc });
                        nodesExplored++;
                        if (nodesExplored >= maxNodes) break;
                    }
                }
                beam = std::move(nextBeam);
            }

            bestMoveId = bestFirst;
            bestSummary = wideToUtf8(legalMoves_[bestMoveId].summary);
            std::ostringstream oss;
            oss << "{\"found\":true,\"nodes_explored\":" << nodesExplored
                << ",\"recommended_move_id\":" << bestMoveId
                << ",\"action_code\":\"" << json::escape(legalMoves_[bestMoveId].actionCode) << "\""
                << ",\"desc\":\"" << json::escape(bestSummary) << "\""
                << ",\"best_eval\":" << bestScore << "}";
            return oss.str();
        }

        int bestSolverMoveId() const override { return bestMoveId; }
        std::string bestSolverSummaryUtf8() const override { return bestSummary; }
    };

    return std::make_shared<SolitaireToolSession>(*this);
}

std::string SolitaireGame::serializeStateForAI() const {
    std::ostringstream oss;
    oss << "游戏: Windows 7 纸牌 (Klondike, " << (drawThree_ ? "翻三张" : "翻一张") << ")\n";
    oss << "得分: " << state_.score << ", 步数: " << state_.moves << "\n";
    oss << "发牌堆剩余: " << state_.stock.size() << " 张\n";
    oss << "废牌堆顶牌: " << (state_.waste.empty() ? "空" : state_.waste.back().shortCode())
        << " (共" << state_.waste.size() << "张)\n";
    oss << "右上角4个收集堆(F0..F3): ";
    for (int f = 0; f < 4; ++f) {
        oss << "F" << f << "=" << (state_.foundations[f].empty() ? "空" : state_.foundations[f].back().shortCode());
        if (f < 3) oss << ", ";
    }
    oss << "\n桌面7列(T0..T6，索引从0开始，??表示暗牌):\n";
    for (int col = 0; col < 7; ++col) {
        oss << "  T" << col << ": ";
        if (state_.tableau[col].empty()) {
            oss << "[空]";
        } else {
            for (size_t i = 0; i < state_.tableau[col].size(); ++i) {
                if (i > 0) oss << " ";
                oss << "[" << i << "]" << state_.tableau[col][i].shortCode();
            }
        }
        oss << "\n";
    }

    auto legal = enumerateLegalMoves();
    oss << "当前候选合法动作代码 (请从中选择最优一步并在回复末尾单独一行输出 `ACTION: <动作代码>`):\n";
    for (const auto& m : legal) {
        oss << "  - " << m.actionCode << " (" << wideToUtf8(m.summary) << ")\n";
    }
    return oss.str();
}

std::optional<SuggestedAction> SolitaireGame::resolveActionCode(const std::string& actionCode) {
    auto legal = enumerateLegalMoves();
    for (const auto& m : legal) {
        if (m.actionCode == actionCode) return m;
    }
    // Flexible prefix match (e.g., "T3->T5" matches "T3:2->T5")
    for (const auto& m : legal) {
        if (actionCode.size() >= 4 && m.actionCode.find(actionCode.substr(0, 2)) == 0 &&
            m.actionCode.find("->") != std::string::npos &&
            actionCode.find("->") != std::string::npos &&
            m.actionCode.substr(m.actionCode.find("->")) == actionCode.substr(actionCode.find("->"))) {
            return m;
        }
    }
    return std::nullopt;
}

bool SolitaireGame::executeActionCode(const std::string& actionCode) {
    auto resolved = resolveActionCode(actionCode);
    std::string code = resolved ? resolved->actionCode : actionCode;
    if (code == "DRAW") {
        drawFromStock();
        return true;
    }
    auto arrow = code.find("->");
    if (arrow == std::string::npos) return false;
    std::string src = code.substr(0, arrow);
    std::string dst = code.substr(arrow + 2);

    if (src == "W") {
        if (state_.waste.empty()) return false;
        selected_ = { PileKind::Waste, 0, static_cast<int>(state_.waste.size()) - 1 };
    } else if (src.size() >= 2 && src[0] == 'T') {
        int col = src[1] - '0';
        if (col < 0 || col >= 7 || state_.tableau[col].empty()) return false;
        int cIdx = static_cast<int>(state_.tableau[col].size()) - 1;
        auto colon = src.find(':');
        if (colon != std::string::npos) {
            cIdx = std::stoi(src.substr(colon + 1));
        }
        selected_ = { PileKind::Tableau, col, cIdx };
    } else {
        return false;
    }

    if (dst.size() >= 2 && dst[0] == 'F') {
        int f = dst[1] - '0';
        if (f >= 0 && f < 4) return tryMoveSelectionTo(PileKind::Foundation, f);
    } else if (dst.size() >= 2 && dst[0] == 'T') {
        int t = dst[1] - '0';
        if (t >= 0 && t < 7) return tryMoveSelectionTo(PileKind::Tableau, t);
    }
    return false;
}

} // namespace w7
