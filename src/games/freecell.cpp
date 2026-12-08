#include "games/freecell.hpp"
#include "common/card_renderer.hpp"
#include "common/json_util.hpp"

#include <random>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <queue>
#include <unordered_set>

namespace w7 {

FreeCellGame::FreeCellGame() {
    newGame();
}

void FreeCellGame::setMode(int modeIndex) {
    mode_ = std::clamp(modeIndex, 0, 2);
    if (mode_ == 1) newGameWithSeed(1);
    else if (mode_ == 2) newGameWithSeed(617);
    else newGame();
}

void FreeCellGame::newGame() {
    std::random_device rd;
    std::mt19937 rng(rd());
    std::uniform_int_distribution<int> dist(1, 1000000);
    newGameWithSeed(dist(rng));
}

void FreeCellGame::newGameWithSeed(int dealNumber) {
    dealNumber_ = std::clamp(dealNumber, 1, 1000000);

    // Authentic Microsoft FreeCell LCG deal algorithm
    // Deck order in MS FreeCell: rank 0..12 (A..K), suits in order C, D, H, S
    std::vector<Card> deck;
    deck.reserve(52);
    const Suit msSuits[4] = { Suit::Clubs, Suit::Diamonds, Suit::Hearts, Suit::Spades };
    for (uint8_t r = 1; r <= 13; ++r) {
        for (int s = 0; s < 4; ++s) {
            deck.push_back(Card{ msSuits[s], r, true });
        }
    }

    uint32_t seed = static_cast<uint32_t>(dealNumber_);
    auto msRand = [&seed]() -> int {
        seed = (seed * 214013u + 2531011u) & 0x7FFFFFFFu;
        return static_cast<int>(seed >> 16);
    };

    state_ = {};
    int col = 0;
    while (!deck.empty()) {
        int pick = msRand() % static_cast<int>(deck.size());
        state_.cascades[col].push_back(deck[pick]);
        deck[pick] = deck.back();
        deck.pop_back();
        col = (col + 1) % 8;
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

void FreeCellGame::restartDeal() {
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

bool FreeCellGame::isCardInFlight(Zone z, int idx, int cIdx) const {
    for (const auto& f : flights_) {
        if (f.dstZone == z && f.dstIdx == idx && f.dstCardIdx == cIdx) return true;
    }
    return false;
}

void FreeCellGame::addFlight(const Card& c, const RectF& from, Zone dstZone, int dstIdx, int dstCardIdx, float duration) {
    RectF to{};
    if (dstZone == Zone::FreeCell) to = freeCellRect(dstIdx);
    else if (dstZone == Zone::Foundation) to = foundationRect(dstIdx);
    else if (dstZone == Zone::Cascade) to = cascadeCardRect(dstIdx, dstCardIdx);
    else return;
    ActiveFlight af;
    af.anim = { c, from, to, 0.0f, duration };
    af.dstZone = dstZone;
    af.dstIdx = dstIdx;
    af.dstCardIdx = dstCardIdx;
    flights_.push_back(af);
}

void FreeCellGame::pushUndo() {
    undoStack_.push_back(state_);
    if (undoStack_.size() > 300) undoStack_.erase(undoStack_.begin());
    started_ = true;
    clearVisualHint();
}

void FreeCellGame::undo() {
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

void FreeCellGame::updateLayout(float width, float height) {
    viewW_ = std::max(460.0f, width);
    viewH_ = std::max(340.0f, height);

    float availW = viewW_ - 32.0f;
    float availH = viewH_ - 32.0f;
    gapX_ = std::clamp(availW * 0.014f, 8.0f, 22.0f);
    float maxByW = (availW - 7.0f * gapX_ - 16.0f) / 8.0f;
    float maxByH = (availH / 3.65f) / 1.38f;
    cardW_ = std::clamp(std::min(maxByW, maxByH) * zoom_, 64.0f, 215.0f);
    cardH_ = cardW_ * 1.38f;
    float totalW = 8.0f * cardW_ + 7.0f * gapX_;
    if (totalW > availW) {
        cardW_ = std::max(58.0f, (availW - 7.0f * gapX_ - 16.0f) / 8.0f);
        cardH_ = cardW_ * 1.38f;
        totalW = 8.0f * cardW_ + 7.0f * gapX_;
    }
    marginX_ = (viewW_ - totalW) * 0.5f;
    topY_ = std::clamp(viewH_ * 0.022f, 14.0f, 26.0f);
    cascadeY_ = topY_ + cardH_ + std::clamp(viewH_ * 0.028f, 18.0f, 34.0f);
}

RectF FreeCellGame::freeCellRect(int idx) const {
    float x = marginX_ + idx * (cardW_ + gapX_ * 0.85f);
    return { x, topY_, cardW_, cardH_ };
}

RectF FreeCellGame::foundationRect(int idx) const {
    float rightEdge = marginX_ + 8.0f * cardW_ + 7.0f * gapX_;
    float x = rightEdge - (4 - idx) * cardW_ - (3 - idx) * (gapX_ * 0.85f);
    return { x, topY_, cardW_, cardH_ };
}

RectF FreeCellGame::cascadeSlotRect(int col) const {
    return { marginX_ + col * (cardW_ + gapX_), cascadeY_, cardW_, cardH_ };
}

float FreeCellGame::cascadeDy(int col) const {
    int count = static_cast<int>(state_.cascades[col].size());
    float maxH = std::max(150.0f, viewH_ - cascadeY_ - cardH_ - 18.0f);
    float ideal = std::min(46.0f, cardH_ * 0.265f);
    if (count <= 1) return ideal;
    float needed = (count - 1) * ideal;
    if (needed > maxH) return std::max(17.0f, maxH / (count - 1));
    return ideal;
}

RectF FreeCellGame::cascadeCardRect(int col, int cardIdx) const {
    return { marginX_ + col * (cardW_ + gapX_), cascadeY_ + cardIdx * cascadeDy(col), cardW_, cardH_ };
}

bool FreeCellGame::isValidSequence(int col, int startIdx) const {
    const auto& c = state_.cascades[col];
    if (startIdx < 0 || startIdx >= static_cast<int>(c.size())) return false;
    for (int i = startIdx; i + 1 < static_cast<int>(c.size()); ++i) {
        if (c[i].sameColor(c[i + 1]) || c[i].rank != c[i + 1].rank + 1) {
            return false;
        }
    }
    return true;
}

int FreeCellGame::maxMovableCount(int targetEmptyCascade) const {
    int emptyFree = 0;
    for (const auto& fc : state_.freeCells) if (!fc.has_value()) emptyFree++;
    int emptyCascades = 0;
    for (int col = 0; col < 8; ++col) {
        if (col == targetEmptyCascade) continue;
        if (state_.cascades[col].empty()) emptyCascades++;
    }
    int mult = (emptyCascades >= 6) ? 64 : (1 << emptyCascades);
    return (1 + emptyFree) * mult;
}

bool FreeCellGame::canPlaceOnFoundation(const Card& c, int fIdx) const {
    const auto& f = state_.foundations[fIdx];
    if (f.empty()) return c.rank == 1;
    return f.back().suit == c.suit && c.rank == f.back().rank + 1;
}

bool FreeCellGame::canPlaceOnCascade(const Card& c, int dstCol) const {
    const auto& dst = state_.cascades[dstCol];
    if (dst.empty()) return true;
    return !dst.back().sameColor(c) && dst.back().rank == c.rank + 1;
}

bool FreeCellGame::isSafeToAutoFoundation(const Card& c) const {
    if (c.rank <= 2) return true;
    int minOpp = 13;
    for (int f = 0; f < 4; ++f) {
        // Determine opposite color foundation minimum
        if (state_.foundations[f].empty()) {
            minOpp = 0;
        }
    }
    // Check specifically opposite color suits
    int oppSuitsFound = 0;
    int minOppRank = 13;
    for (int s = 0; s < 4; ++s) {
        Card dummy{ static_cast<Suit>(s), 1, true };
        if (dummy.sameColor(c)) continue;
        int rankOfSuit = 0;
        for (int f = 0; f < 4; ++f) {
            if (!state_.foundations[f].empty() && state_.foundations[f].back().suit == static_cast<Suit>(s)) {
                rankOfSuit = state_.foundations[f].back().rank;
                break;
            }
        }
        minOppRank = std::min(minOppRank, rankOfSuit);
        oppSuitsFound++;
    }
    if (oppSuitsFound < 2) return false;
    return c.rank <= minOppRank + 1;
}

void FreeCellGame::performAutoSafeFoundations() {
    bool progress = true;
    int chain = 0;
    while (progress) {
        progress = false;
        for (int fc = 0; fc < 4; ++fc) {
            if (!state_.freeCells[fc]) continue;
            Card c = *state_.freeCells[fc];
            if (!isSafeToAutoFoundation(c)) continue;
            for (int f = 0; f < 4; ++f) {
                if (canPlaceOnFoundation(c, f)) {
                    RectF from = freeCellRect(fc);
                    state_.freeCells[fc].reset();
                    state_.foundations[f].push_back(c);
                    addFlight(c, from, Zone::Foundation, f, static_cast<int>(state_.foundations[f].size()) - 1, 0.16f + chain * 0.035f);
                    chain++;
                    progress = true;
                    break;
                }
            }
        }
        for (int col = 0; col < 8; ++col) {
            auto& pile = state_.cascades[col];
            if (pile.empty()) continue;
            Card c = pile.back();
            if (!isSafeToAutoFoundation(c)) continue;
            for (int f = 0; f < 4; ++f) {
                if (canPlaceOnFoundation(c, f)) {
                    RectF from = cascadeCardRect(col, static_cast<int>(pile.size()) - 1);
                    pile.pop_back();
                    state_.foundations[f].push_back(c);
                    addFlight(c, from, Zone::Foundation, f, static_cast<int>(state_.foundations[f].size()) - 1, 0.16f + chain * 0.035f);
                    chain++;
                    progress = true;
                    break;
                }
            }
        }
    }
    checkWin();
}

bool FreeCellGame::tryMoveSelectionTo(Zone dstZone, int dstIdx) {
    if (selected_.zone == Zone::None) return false;
    if (selected_.zone == dstZone && selected_.idx == dstIdx) return false;

    std::vector<Card> moving;
    std::vector<RectF> srcRects;
    if (selected_.zone == Zone::FreeCell) {
        if (!state_.freeCells[selected_.idx]) return false;
        moving.push_back(*state_.freeCells[selected_.idx]);
        srcRects.push_back(freeCellRect(selected_.idx));
    } else if (selected_.zone == Zone::Cascade) {
        const auto& pile = state_.cascades[selected_.idx];
        if (!isValidSequence(selected_.idx, selected_.cardIdx)) return false;
        for (int i = selected_.cardIdx; i < static_cast<int>(pile.size()); ++i) {
            moving.push_back(pile[i]);
            srcRects.push_back(cascadeCardRect(selected_.idx, i));
        }
    } else {
        return false;
    }

    if (dstZone == Zone::FreeCell) {
        if (moving.size() != 1 || state_.freeCells[dstIdx].has_value()) return false;
        pushUndo();
        if (selected_.zone == Zone::FreeCell) state_.freeCells[selected_.idx].reset();
        else state_.cascades[selected_.idx].pop_back();
        state_.freeCells[dstIdx] = moving[0];
        addFlight(moving[0], srcRects[0], Zone::FreeCell, dstIdx, 0, 0.14f);
        state_.moves++;
        selected_ = {};
        performAutoSafeFoundations();
        return true;
    }

    if (dstZone == Zone::Foundation) {
        if (moving.size() != 1 || !canPlaceOnFoundation(moving[0], dstIdx)) return false;
        pushUndo();
        if (selected_.zone == Zone::FreeCell) state_.freeCells[selected_.idx].reset();
        else state_.cascades[selected_.idx].pop_back();
        state_.foundations[dstIdx].push_back(moving[0]);
        addFlight(moving[0], srcRects[0], Zone::Foundation, dstIdx, static_cast<int>(state_.foundations[dstIdx].size()) - 1, 0.15f);
        state_.moves++;
        selected_ = {};
        performAutoSafeFoundations();
        return true;
    }

    if (dstZone == Zone::Cascade) {
        if (!canPlaceOnCascade(moving[0], dstIdx)) return false;
        int limit = maxMovableCount(state_.cascades[dstIdx].empty() ? dstIdx : -1);
        if (static_cast<int>(moving.size()) > limit) return false;

        pushUndo();
        if (selected_.zone == Zone::FreeCell) {
            state_.freeCells[selected_.idx].reset();
        } else {
            auto& src = state_.cascades[selected_.idx];
            src.erase(src.begin() + selected_.cardIdx, src.end());
        }
        auto& dst = state_.cascades[dstIdx];
        int baseIdx = static_cast<int>(dst.size());
        dst.insert(dst.end(), moving.begin(), moving.end());
        for (size_t i = 0; i < moving.size(); ++i) {
            addFlight(moving[i], srcRects[i], Zone::Cascade, dstIdx, baseIdx + static_cast<int>(i), 0.14f);
        }
        state_.moves++;
        selected_ = {};
        performAutoSafeFoundations();
        return true;
    }
    return false;
}

void FreeCellGame::checkWin() {
    int total = 0;
    for (const auto& f : state_.foundations) total += static_cast<int>(f.size());
    if (total == 52 && !won_) {
        won_ = true;
        spawnCelebration();
    }
}

void FreeCellGame::spawnCelebration() {
    particles_.clear();
    std::mt19937 rng(2026);
    std::uniform_real_distribution<float> vx(-260.0f, 260.0f);
    std::uniform_real_distribution<float> vy(-420.0f, -180.0f);
    for (int f = 0; f < 4; ++f) {
        RectF fr = foundationRect(f);
        Suit s = state_.foundations[f].empty() ? static_cast<Suit>(f) : state_.foundations[f].back().suit;
        for (int k = 0; k < 6; ++k) {
            CelebrationParticle p;
            p.x = fr.centerX();
            p.y = fr.centerY();
            p.vx = vx(rng);
            p.vy = vy(rng);
            p.isCard = true;
            p.card = Card{ s, static_cast<uint8_t>(13 - k), true };
            particles_.push_back(p);
        }
    }
}

void FreeCellGame::onTick(float dt) {
    if (started_ && !won_) elapsedSec_ += dt;
    for (auto& f : flights_) f.anim.elapsed += dt;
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
            if (p.x < 32.0f || p.x > viewW_ - 32.0f) p.vx = -p.vx;
        }
    }
}

bool FreeCellGame::onMouseDown(float x, float y, bool leftButton, bool rightButton) {
    if (won_) return false;
    clearVisualHint();

    if (rightButton) {
        performAutoSafeFoundations();
        return true;
    }
    if (!leftButton) return false;

    // 1. FreeCells
    for (int i = 0; i < 4; ++i) {
        RectF r = freeCellRect(i);
        if (r.contains(x, y)) {
            if (selected_.zone != Zone::None && !state_.freeCells[i].has_value()) {
                if (tryMoveSelectionTo(Zone::FreeCell, i)) return true;
            }
            if (state_.freeCells[i].has_value()) {
                selected_ = { Zone::FreeCell, i, 0 };
                dragging_ = true;
                dragSrc_ = selected_;
                dragCards_ = { *state_.freeCells[i] };
                dragOffsetX_ = x - r.x;
                dragOffsetY_ = y - r.y;
                dragMouseX_ = dragStartX_ = x;
                dragMouseY_ = dragStartY_ = y;
            } else {
                selected_ = {};
            }
            return true;
        }
    }

    // 2. Foundations
    for (int f = 0; f < 4; ++f) {
        if (foundationRect(f).contains(x, y)) {
            if (selected_.zone != Zone::None) tryMoveSelectionTo(Zone::Foundation, f);
            else selected_ = {};
            return true;
        }
    }

    // 3. Cascades
    for (int col = 0; col < 8; ++col) {
        const auto& pile = state_.cascades[col];
        if (pile.empty()) {
            if (cascadeSlotRect(col).contains(x, y)) {
                if (selected_.zone != Zone::None) tryMoveSelectionTo(Zone::Cascade, col);
                return true;
            }
            continue;
        }
        for (int i = static_cast<int>(pile.size()) - 1; i >= 0; --i) {
            RectF cr = cascadeCardRect(col, i);
            if (cr.contains(x, y)) {
                if (selected_.zone != Zone::None && !(selected_.zone == Zone::Cascade && selected_.idx == col)) {
                    if (tryMoveSelectionTo(Zone::Cascade, col)) return true;
                }
                int count = static_cast<int>(pile.size()) - i;
                if (isValidSequence(col, i) && count <= maxMovableCount(-1)) {
                    selected_ = { Zone::Cascade, col, i };
                    dragging_ = true;
                    dragSrc_ = selected_;
                    dragCards_.assign(pile.begin() + i, pile.end());
                    dragOffsetX_ = x - cr.x;
                    dragOffsetY_ = y - cr.y;
                    dragMouseX_ = dragStartX_ = x;
                    dragMouseY_ = dragStartY_ = y;
                } else {
                    selected_ = {};
                }
                return true;
            }
        }
    }
    selected_ = {};
    return true;
}

bool FreeCellGame::onMouseMove(float x, float y, bool leftDown, bool /*rightDown*/) {
    if (dragging_ && leftDown) {
        dragMouseX_ = x;
        dragMouseY_ = y;
        return true;
    }
    return false;
}

bool FreeCellGame::onMouseUp(float x, float y, bool leftButton, bool /*rightButton*/) {
    if (!leftButton || !dragging_) return false;
    dragging_ = false;
    dragCards_.clear();

    if (std::hypot(x - dragStartX_, y - dragStartY_) < 6.0f) return true;

    RectF dropRect{ x - dragOffsetX_, y - dragOffsetY_, cardW_, cardH_ };
    auto overlap = [](const RectF& a, const RectF& b) -> float {
        float ox = std::max(0.0f, std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x));
        float oy = std::max(0.0f, std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y));
        return ox * oy;
    };

    float bestArea = 0.0f;
    Zone bestZone = Zone::None;
    int bestIdx = -1;

    for (int i = 0; i < 4; ++i) {
        float a = overlap(dropRect, freeCellRect(i));
        if (a > bestArea) { bestArea = a; bestZone = Zone::FreeCell; bestIdx = i; }
    }
    for (int f = 0; f < 4; ++f) {
        float a = overlap(dropRect, foundationRect(f));
        if (a > bestArea) { bestArea = a; bestZone = Zone::Foundation; bestIdx = f; }
    }
    for (int col = 0; col < 8; ++col) {
        RectF target = state_.cascades[col].empty()
                           ? cascadeSlotRect(col)
                           : cascadeCardRect(col, static_cast<int>(state_.cascades[col].size()) - 1);
        float a = overlap(dropRect, target);
        if (a > bestArea) { bestArea = a; bestZone = Zone::Cascade; bestIdx = col; }
    }

    selected_ = dragSrc_;
    if (bestZone != Zone::None && bestArea > 180.0f) {
        size_t beforeF = flights_.size();
        if (!tryMoveSelectionTo(bestZone, bestIdx)) {
            selected_ = {};
        } else {
            float dy = std::min(28.0f, cardH_ * 0.23f);
            size_t count = 0;
            for (size_t i = beforeF; i < flights_.size(); ++i) {
                if (flights_[i].dstZone == bestZone && flights_[i].dstIdx == bestIdx) {
                    flights_[i].anim.from = { dropRect.x, dropRect.y + count * dy, cardW_, cardH_ };
                    flights_[i].anim.duration = 0.085f;
                    count++;
                }
            }
        }
    } else {
        selected_ = {};
    }
    return true;
}

bool FreeCellGame::onDoubleClick(float x, float y) {
    if (won_) return false;
    clearVisualHint();

    auto sendToFoundationOrCell = [&](Zone z, int idx, int cIdx, const Card& c) -> bool {
        selected_ = { z, idx, cIdx };
        for (int f = 0; f < 4; ++f) {
            if (canPlaceOnFoundation(c, f)) return tryMoveSelectionTo(Zone::Foundation, f);
        }
        if (z != Zone::FreeCell) {
            for (int fc = 0; fc < 4; ++fc) {
                if (!state_.freeCells[fc].has_value()) return tryMoveSelectionTo(Zone::FreeCell, fc);
            }
        }
        selected_ = {};
        return false;
    };

    for (int i = 0; i < 4; ++i) {
        if (state_.freeCells[i].has_value() && freeCellRect(i).contains(x, y)) {
            return sendToFoundationOrCell(Zone::FreeCell, i, 0, *state_.freeCells[i]);
        }
    }
    for (int col = 0; col < 8; ++col) {
        const auto& pile = state_.cascades[col];
        if (!pile.empty()) {
            int top = static_cast<int>(pile.size()) - 1;
            if (cascadeCardRect(col, top).contains(x, y)) {
                return sendToFoundationOrCell(Zone::Cascade, col, top, pile.back());
            }
        }
    }
    return false;
}

void FreeCellGame::render(HDC hdc, float width, float height, float animTime) {
    updateLayout(width, height);
    render::drawGreenFeltBackground(hdc, width, height);

    // 1. Empty slots & deal badge
    {
        using namespace Gdiplus;
        Graphics g(hdc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

        for (int i = 0; i < 4; ++i) {
            bool hidden = !state_.freeCells[i].has_value() ||
                          (dragging_ && dragSrc_.zone == Zone::FreeCell && dragSrc_.idx == i) ||
                          isCardInFlight(Zone::FreeCell, i, 0);
            if (hidden) render::drawEmptySlot(g, freeCellRect(i), L"空位");
        }

        float midX = (freeCellRect(3).x + freeCellRect(3).w + foundationRect(0).x) * 0.5f;
        if (foundationRect(0).x - (freeCellRect(3).x + freeCellRect(3).w) > 36.0f) {
            FontFamily ff(L"Segoe UI");
            Font f(&ff, 12.0f, FontStyleBold, UnitPixel);
            StringFormat sf;
            sf.SetAlignment(StringAlignmentCenter);
            sf.SetLineAlignment(StringAlignmentCenter);
            SolidBrush b(Color(165, 220, 250, 230));
            std::wstring txt = L"#" + std::to_wstring(dealNumber_);
            g.DrawString(txt.c_str(), -1, &f, Gdiplus::RectF(midX - 36.0f, topY_ + 20.0f, 72.0f, 36.0f), &sf, &b);
        }

        for (int f = 0; f < 4; ++f) {
            const auto& pile = state_.foundations[f];
            bool topHidden = !pile.empty() && isCardInFlight(Zone::Foundation, f, static_cast<int>(pile.size()) - 1);
            if (pile.empty() || (topHidden && pile.size() == 1)) {
                render::drawEmptySlot(g, foundationRect(f), L"A");
            }
        }
        for (int col = 0; col < 8; ++col) {
            if (state_.cascades[col].empty()) render::drawEmptySlot(g, cascadeSlotRect(col));
        }
    }

    // 2. Cached AlphaBlend cards
    for (int i = 0; i < 4; ++i) {
        if (!state_.freeCells[i].has_value()) continue;
        if (dragging_ && dragSrc_.zone == Zone::FreeCell && dragSrc_.idx == i) continue;
        if (isCardInFlight(Zone::FreeCell, i, 0)) continue;
        bool sel = (!dragging_ && selected_.zone == Zone::FreeCell && selected_.idx == i);
        render::drawCardCached(hdc, *state_.freeCells[i], freeCellRect(i), sel);
    }

    for (int f = 0; f < 4; ++f) {
        const auto& pile = state_.foundations[f];
        if (pile.empty()) continue;
        int topIdx = static_cast<int>(pile.size()) - 1;
        if (isCardInFlight(Zone::Foundation, f, topIdx)) {
            if (topIdx > 0) render::drawCardCached(hdc, pile[topIdx - 1], foundationRect(f));
        } else {
            render::drawCardCached(hdc, pile.back(), foundationRect(f));
        }
    }

    for (int col = 0; col < 8; ++col) {
        const auto& pile = state_.cascades[col];
        for (int i = 0; i < static_cast<int>(pile.size()); ++i) {
            if (dragging_ && dragSrc_.zone == Zone::Cascade && dragSrc_.idx == col && i >= dragSrc_.cardIdx) break;
            if (isCardInFlight(Zone::Cascade, col, i)) continue;
            bool sel = (!dragging_ && selected_.zone == Zone::Cascade && selected_.idx == col && i >= selected_.cardIdx);
            render::drawCardCached(hdc, pile[i], cascadeCardRect(col, i), sel);
        }
    }

    // Smooth flying cards
    for (const auto& fl : flights_) {
        render::drawCardCached(hdc, fl.anim.card, fl.anim.currentRect(), false, true);
    }

    // Dragging cards
    if (dragging_ && !dragCards_.empty()) {
        float dy = std::min(28.0f, cardH_ * 0.23f);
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
        sub << L"牌局编号: #" << dealNumber_ << L"   步数: " << state_.moves
            << L"   用时: " << static_cast<int>(elapsedSec_) << L"秒\n点击「新游戏」或按 F2 挑战下一局！";
        render::drawWinBanner(hdc, width, height, L"恭喜通关 · 空当接龙胜利！", sub.str(), particles_);
    }
}

std::wstring FreeCellGame::statusLeft() const {
    return L"空当接龙 · 牌局 #" + std::to_wstring(dealNumber_);
}

std::wstring FreeCellGame::statusCenter() const {
    int rem = 52;
    for (const auto& f : state_.foundations) rem -= static_cast<int>(f.size());
    std::wostringstream oss;
    oss << L"剩余牌数: " << rem << L"   步数: " << state_.moves
        << L"   最大连移: " << maxMovableCount(-1) << L"张";
    return oss.str();
}

std::wstring FreeCellGame::statusRight() const {
    int sec = static_cast<int>(elapsedSec_);
    std::wostringstream oss;
    oss << L"时间: " << std::setw(2) << std::setfill(L'0') << (sec / 60)
        << L":" << std::setw(2) << std::setfill(L'0') << (sec % 60);
    return oss.str();
}

std::vector<SuggestedAction> FreeCellGame::enumerateLegalMoves() const {
    std::vector<SuggestedAction> list;

    // 1. To Foundation
    for (int i = 0; i < 4; ++i) {
        if (!state_.freeCells[i]) continue;
        for (int f = 0; f < 4; ++f) {
            if (canPlaceOnFoundation(*state_.freeCells[i], f)) {
                SuggestedAction a;
                a.valid = true;
                a.actionCode = "C" + std::to_string(i) + "->F" + std::to_string(f);
                a.summary = L"将空当 " + std::to_wstring(i + 1) + L" 的 " + utf8ToWide(state_.freeCells[i]->shortCode()) + L" 收入收集堆";
                a.visual = { true, true, freeCellRect(i), foundationRect(f), L"收牌", false };
                list.push_back(a);
                break;
            }
        }
    }
    for (int col = 0; col < 8; ++col) {
        const auto& pile = state_.cascades[col];
        if (pile.empty()) continue;
        for (int f = 0; f < 4; ++f) {
            if (canPlaceOnFoundation(pile.back(), f)) {
                SuggestedAction a;
                a.valid = true;
                a.actionCode = "T" + std::to_string(col) + "->F" + std::to_string(f);
                a.summary = L"将第 " + std::to_wstring(col + 1) + L" 列的 " + utf8ToWide(pile.back().shortCode()) + L" 收入收集堆";
                a.visual = { true, true, cascadeCardRect(col, static_cast<int>(pile.size()) - 1), foundationRect(f), L"收牌", false };
                list.push_back(a);
                break;
            }
        }
    }

    // 2. FreeCell -> Cascade (non-empty AND empty cascades)
    for (int i = 0; i < 4; ++i) {
        if (!state_.freeCells[i]) continue;
        const Card& c = *state_.freeCells[i];
        bool usedEmpty = false;
        for (int dst = 0; dst < 8; ++dst) {
            bool dstEmpty = state_.cascades[dst].empty();
            if (dstEmpty && usedEmpty) continue;
            if (!canPlaceOnCascade(c, dst)) continue;
            if (dstEmpty) usedEmpty = true;
            SuggestedAction a;
            a.valid = true;
            a.actionCode = "C" + std::to_string(i) + "->T" + std::to_string(dst);
            a.summary = L"将空当 " + std::to_wstring(i + 1) + L" 的 " + utf8ToWide(c.shortCode()) +
                        L" 移回第 " + std::to_wstring(dst + 1) + L" 列" + (dstEmpty ? L"（空列）" : L"");
            RectF dstRc = dstEmpty ? cascadeSlotRect(dst) : cascadeCardRect(dst, static_cast<int>(state_.cascades[dst].size()) - 1);
            a.visual = { true, true, freeCellRect(i), dstRc, L"释放空当", false };
            list.push_back(a);
        }
    }

    // 3. Cascade -> Cascade (all valid supermoves INCLUDING splitting sequences!)
    for (int src = 0; src < 8; ++src) {
        const auto& sp = state_.cascades[src];
        if (sp.empty()) continue;
        int topSeqStart = static_cast<int>(sp.size()) - 1;
        while (topSeqStart > 0 && !sp[topSeqStart - 1].sameColor(sp[topSeqStart]) &&
               sp[topSeqStart - 1].rank == sp[topSeqStart].rank + 1) {
            --topSeqStart;
        }
        for (int seqStart = topSeqStart; seqStart < static_cast<int>(sp.size()); ++seqStart) {
            int len = static_cast<int>(sp.size()) - seqStart;
            bool usedEmpty = false;
            for (int dst = 0; dst < 8; ++dst) {
                if (src == dst) continue;
                bool dstEmpty = state_.cascades[dst].empty();
                if (seqStart == 0 && dstEmpty) continue;
                if (dstEmpty && usedEmpty) continue;
                if (!canPlaceOnCascade(sp[seqStart], dst)) continue;
                int limit = maxMovableCount(dstEmpty ? dst : -1);
                if (len > limit) continue;
                if (dstEmpty) usedEmpty = true;

                SuggestedAction a;
                a.valid = true;
                a.actionCode = "T" + std::to_string(src) + ":" + std::to_string(seqStart) + "->T" + std::to_string(dst);
                a.summary = L"把第 " + std::to_wstring(src + 1) + L" 列的 " + utf8ToWide(sp[seqStart].shortCode()) +
                            (len > 1 ? (L" 等" + std::to_wstring(len) + L"张") : L"") +
                            L" 移到第 " + std::to_wstring(dst + 1) + L" 列" + (dstEmpty ? L"（空列）" : L"");
                RectF dstRc = dstEmpty
                                  ? cascadeSlotRect(dst)
                                  : cascadeCardRect(dst, static_cast<int>(state_.cascades[dst].size()) - 1);
                a.visual = { true, true, cascadeCardRect(src, seqStart), dstRc, L"整理牌列", false };
                list.push_back(a);
            }
        }
    }

    // 4. Cascade top -> Empty FreeCell
    int emptyFc = -1;
    for (int i = 0; i < 4; ++i) {
        if (!state_.freeCells[i]) { emptyFc = i; break; }
    }
    if (emptyFc >= 0) {
        for (int col = 0; col < 8; ++col) {
            const auto& pile = state_.cascades[col];
            if (pile.size() <= 1) continue;
            SuggestedAction a;
            a.valid = true;
            a.actionCode = "T" + std::to_string(col) + "->C" + std::to_string(emptyFc);
            a.summary = L"把第 " + std::to_wstring(col + 1) + L" 列顶牌 " + utf8ToWide(pile.back().shortCode()) +
                        L" 暂存到空当 " + std::to_wstring(emptyFc + 1);
            a.visual = { true, true, cascadeCardRect(col, static_cast<int>(pile.size()) - 1), freeCellRect(emptyFc), L"暂存空当", false };
            list.push_back(a);
        }
    }

    return list;
}

SuggestedAction FreeCellGame::computeLocalHint() {
    auto session = createAIToolSession();
    session->runDeepSolverJson(6000);
    int best = session->bestSolverMoveId();
    if (best >= 0 && best < static_cast<int>(session->legalMoves().size())) {
        return session->legalMoves()[best];
    }
    auto moves = enumerateLegalMoves();
    if (moves.empty()) {
        return { false, "", L"当前已无可用步数，建议按 Ctrl+Z 撤销几步重新规划！", {} };
    }
    return moves.front();
}

std::shared_ptr<AIToolSession> FreeCellGame::createAIToolSession() const {
    class FreeCellToolSession : public AIToolSession {
    public:
        FreeCellGame simGame;
        int bestMoveId = -1;
        std::string bestSummary;

        explicit FreeCellToolSession(const FreeCellGame& src) {
            simGame = src;
            simGame.flights_.clear();
            simGame.undoStack_.clear();
            legalMoves_ = simGame.enumerateLegalMoves();
        }

        // Strong A* heuristic: foundation count + empty freecells/cascades + ordered runs - buried needed cards
        static int evalState(const State& st) {
            int foundCount = 0;
            std::array<int, 4> suitTop{};
            for (const auto& f : st.foundations) {
                foundCount += static_cast<int>(f.size());
                if (!f.empty()) suitTop[static_cast<int>(f.back().suit)] = f.back().rank;
            }
            int emptyFc = 0;
            for (const auto& fc : st.freeCells) if (!fc) emptyFc++;

            int emptyCols = 0;
            int orderedLinks = 0;
            int buriedPenalty = 0;
            for (const auto& col : st.cascades) {
                if (col.empty()) { emptyCols++; continue; }
                int n = static_cast<int>(col.size());
                for (int i = 0; i < n; ++i) {
                    const Card& c = col[i];
                    int needRank = suitTop[static_cast<int>(c.suit)] + 1;
                    if (c.rank == needRank) {
                        buriedPenalty += (n - 1 - i) * 32;
                    } else if (c.rank == needRank + 1) {
                        buriedPenalty += (n - 1 - i) * 12;
                    }
                    if (i > 0 && !col[i - 1].sameColor(c) && col[i - 1].rank == c.rank + 1) {
                        orderedLinks++;
                    }
                }
            }
            return foundCount * 160 + emptyFc * 55 + emptyCols * 115 + orderedLinks * 24 - buriedPenalty;
        }

        static uint64_t hashState(const State& st) {
            uint64_t h = 1469598103934665603ULL;
            auto mix = [&](uint64_t v) { h ^= v; h *= 1099511628211ULL; };
            std::array<uint8_t, 4> fcs{};
            for (int i = 0; i < 4; ++i) {
                fcs[i] = st.freeCells[i] ? static_cast<uint8_t>((static_cast<int>(st.freeCells[i]->suit) << 4) | st.freeCells[i]->rank) : 0;
            }
            std::sort(fcs.begin(), fcs.end());
            for (uint8_t v : fcs) mix(v);
            for (int f = 0; f < 4; ++f) {
                mix(st.foundations[f].empty() ? 0 : ((static_cast<uint64_t>(st.foundations[f].back().suit) << 5) | st.foundations[f].back().rank));
            }
            for (int c = 0; c < 8; ++c) {
                mix(0x200 + c);
                for (const auto& cd : st.cascades[c]) {
                    mix((static_cast<uint64_t>(cd.suit) << 4) | cd.rank);
                }
            }
            return h;
        }

        std::string getEngineCodeAndRulesUtf8() const override {
            return
                "=== Win7 空当接龙 (FreeCell) C++20 底层引擎规则 ===\n"
                "1. 全部52张牌明牌，目标是将4花色从 A 到 K 收入右上角收集堆 F0..F3；\n"
                "2. 左上角4个空当 C0..C3 各可暂存1张牌；\n"
                "3. 超级连移公式 maxMovableCount = (1 + emptyFreeCells) * (1 << emptyNonTargetCascades)；\n"
                "4. 每次移动后引擎会自动把安全牌收上收集堆 (performAutoSafeFoundations)；\n"
                "5. 高胜率战略：尽量保持至少2个空当与1个空列，优先挖出被压在深处的 A/2/3/4 小牌！";
        }

        std::string getBoardStateJson() const override {
            std::ostringstream oss;
            oss << "{\"game\":\"FreeCell\",\"deal_number\":" << simGame.dealNumber_
                << ",\"max_supermove\":" << simGame.maxMovableCount(-1)
                << ",\"freecells\":[";
            for (int i = 0; i < 4; ++i) {
                if (i > 0) oss << ",";
                oss << "\"" << (simGame.state_.freeCells[i] ? simGame.state_.freeCells[i]->shortCode() : "") << "\"";
            }
            oss << "],\"foundations\":[";
            for (int f = 0; f < 4; ++f) {
                if (f > 0) oss << ",";
                oss << "\"" << (simGame.state_.foundations[f].empty() ? "" : simGame.state_.foundations[f].back().shortCode()) << "\"";
            }
            oss << "],\"cascades\":[";
            for (int c = 0; c < 8; ++c) {
                if (c > 0) oss << ",";
                oss << "[";
                for (size_t i = 0; i < simGame.state_.cascades[c].size(); ++i) {
                    if (i > 0) oss << ",";
                    oss << "\"" << simGame.state_.cascades[c][i].shortCode() << "\"";
                }
                oss << "]";
            }
            oss << "]}";
            return oss.str();
        }

        std::string simulateMovesJson(const std::vector<int>& moveIds) const override {
            FreeCellGame copy = simGame;
            int beforeEval = evalState(copy.state_);
            int executed = 0;
            for (int mid : moveIds) {
                auto moves = copy.enumerateLegalMoves();
                if (mid < 0 || mid >= static_cast<int>(moves.size())) break;
                if (!copy.executeActionCode(moves[mid].actionCode)) break;
                executed++;
            }
            int afterEval = evalState(copy.state_);
            std::ostringstream oss;
            oss << "{\"executed_steps\":" << executed
                << ",\"eval_before\":" << beforeEval
                << ",\"eval_after\":" << afterEval
                << ",\"eval_delta\":" << (afterEval - beforeEval)
                << ",\"won\":" << (copy.isWon() ? "true" : "false")
                << ",\"max_supermove_after\":" << copy.maxMovableCount(-1) << "}";
            return oss.str();
        }

        std::string runDeepSolverJson(int maxNodes) override {
            if (legalMoves_.empty()) {
                bestMoveId = -1;
                bestSummary = "当前无合法走法";
                return "{\"found\":false,\"reason\":\"no_legal_moves\"}";
            }

            struct PQNode {
                int priority;
                int depth;
                int firstMoveId;
                FreeCellGame g;
                bool operator<(const PQNode& o) const { return priority < o.priority; }
            };

            std::priority_queue<PQNode> pq;
            std::unordered_set<uint64_t> visited;
            visited.insert(hashState(simGame.state_));

            int nodesExplored = 0;
            int bestScore = -1000000;
            int bestFirst = 0;
            bool solvedToWin = false;

            for (int i = 0; i < static_cast<int>(legalMoves_.size()); ++i) {
                FreeCellGame nxt = simGame;
                if (!nxt.executeActionCode(legalMoves_[i].actionCode)) continue;
                uint64_t h = hashState(nxt.state_);
                if (!visited.insert(h).second) continue;
                int sc = evalState(nxt.state_);
                if (nxt.isWon()) {
                    bestMoveId = i;
                    bestSummary = wideToUtf8(legalMoves_[i].summary);
                    return "{\"found\":true,\"solved_to_win\":true,\"nodes_explored\":1,\"recommended_move_id\":" +
                           std::to_string(i) + ",\"action_code\":\"" + json::escape(legalMoves_[i].actionCode) +
                           "\",\"desc\":\"" + json::escape(bestSummary) + "\"}";
                }
                if (sc > bestScore) { bestScore = sc; bestFirst = i; }
                pq.push({ sc, 1, i, std::move(nxt) });
                nodesExplored++;
            }

            while (!pq.empty() && nodesExplored < maxNodes) {
                PQNode cur = pq.top();
                pq.pop();
                if (cur.depth >= 18) continue;

                auto moves = cur.g.enumerateLegalMoves();
                for (size_t m = 0; m < std::min<size_t>(moves.size(), 12); ++m) {
                    FreeCellGame nxt = cur.g;
                    if (!nxt.executeActionCode(moves[m].actionCode)) continue;
                    uint64_t h = hashState(nxt.state_);
                    if (!visited.insert(h).second) continue;
                    int sc = evalState(nxt.state_) - cur.depth * 8;
                    if (nxt.isWon()) {
                        bestFirst = cur.firstMoveId;
                        bestScore = 1000000;
                        solvedToWin = true;
                        break;
                    }
                    if (sc > bestScore) { bestScore = sc; bestFirst = cur.firstMoveId; }
                    pq.push({ sc, cur.depth + 1, cur.firstMoveId, std::move(nxt) });
                    nodesExplored++;
                    if (nodesExplored >= maxNodes) break;
                }
                if (solvedToWin) break;
            }

            bestMoveId = bestFirst;
            bestSummary = wideToUtf8(legalMoves_[bestMoveId].summary);
            std::ostringstream oss;
            oss << "{\"found\":true,\"solved_to_win\":" << (solvedToWin ? "true" : "false")
                << ",\"nodes_explored\":" << nodesExplored
                << ",\"recommended_move_id\":" << bestMoveId
                << ",\"action_code\":\"" << json::escape(legalMoves_[bestMoveId].actionCode) << "\""
                << ",\"desc\":\"" << json::escape(bestSummary) << "\""
                << ",\"best_eval\":" << bestScore << "}";
            return oss.str();
        }

        int bestSolverMoveId() const override { return bestMoveId; }
        std::string bestSolverSummaryUtf8() const override { return bestSummary; }
    };

    return std::make_shared<FreeCellToolSession>(*this);
}

std::string FreeCellGame::serializeStateForAI() const {
    std::ostringstream oss;
    oss << "游戏: Windows 7 空当接龙 (FreeCell 牌局 #" << dealNumber_ << ")\n";
    oss << "步数: " << state_.moves << ", 当前最大连移张数: " << maxMovableCount(-1) << "\n";
    oss << "左上角4个空当(C0..C3): ";
    for (int i = 0; i < 4; ++i) {
        oss << "C" << i << "=" << (state_.freeCells[i] ? state_.freeCells[i]->shortCode() : "空");
        if (i < 3) oss << ", ";
    }
    oss << "\n右上角4个收集堆(F0..F3): ";
    for (int f = 0; f < 4; ++f) {
        oss << "F" << f << "=" << (state_.foundations[f].empty() ? "空" : state_.foundations[f].back().shortCode());
        if (f < 3) oss << ", ";
    }
    oss << "\n桌面8列(T0..T7，索引从0开始，所有牌明牌):\n";
    for (int col = 0; col < 8; ++col) {
        oss << "  T" << col << ": ";
        if (state_.cascades[col].empty()) oss << "[空]";
        else {
            for (size_t i = 0; i < state_.cascades[col].size(); ++i) {
                if (i > 0) oss << " ";
                oss << "[" << i << "]" << state_.cascades[col][i].shortCode();
            }
        }
        oss << "\n";
    }
    auto legal = enumerateLegalMoves();
    oss << "候选合法动作代码 (请选择最利于释放小牌/腾出空列的一步，并在回复末尾单独一行输出 `ACTION: <动作代码>`):\n";
    for (size_t i = 0; i < std::min<size_t>(legal.size(), 18); ++i) {
        oss << "  - " << legal[i].actionCode << " (" << wideToUtf8(legal[i].summary) << ")\n";
    }
    return oss.str();
}

std::optional<SuggestedAction> FreeCellGame::resolveActionCode(const std::string& actionCode) {
    auto legal = enumerateLegalMoves();
    for (const auto& m : legal) {
        if (m.actionCode == actionCode) return m;
    }
    // Manual fallback parse
    auto arrow = actionCode.find("->");
    if (arrow == std::string::npos) return std::nullopt;
    std::string src = actionCode.substr(0, arrow);
    std::string dst = actionCode.substr(arrow + 2);
    if (src.size() < 2 || dst.size() < 2) return std::nullopt;

    RectF fromR{}, toR{};
    if (src[0] == 'C') {
        int i = src[1] - '0';
        if (i < 0 || i >= 4 || !state_.freeCells[i]) return std::nullopt;
        fromR = freeCellRect(i);
    } else if (src[0] == 'T') {
        int col = src[1] - '0';
        if (col < 0 || col >= 8 || state_.cascades[col].empty()) return std::nullopt;
        int idx = static_cast<int>(state_.cascades[col].size()) - 1;
        auto colon = src.find(':');
        if (colon != std::string::npos) {
            try { idx = std::stoi(src.substr(colon + 1)); } catch (...) {}
        }
        if (!isValidSequence(col, idx)) return std::nullopt;
        fromR = cascadeCardRect(col, idx);
    } else return std::nullopt;

    if (dst[0] == 'C') {
        int i = dst[1] - '0';
        if (i < 0 || i >= 4 || state_.freeCells[i]) return std::nullopt;
        toR = freeCellRect(i);
    } else if (dst[0] == 'F') {
        int f = dst[1] - '0';
        if (f < 0 || f >= 4) return std::nullopt;
        toR = foundationRect(f);
    } else if (dst[0] == 'T') {
        int col = dst[1] - '0';
        if (col < 0 || col >= 8) return std::nullopt;
        toR = state_.cascades[col].empty()
                  ? cascadeSlotRect(col)
                  : cascadeCardRect(col, static_cast<int>(state_.cascades[col].size()) - 1);
    } else return std::nullopt;

    SuggestedAction a;
    a.valid = true;
    a.actionCode = actionCode;
    a.summary = L"AI 推荐移动: " + utf8ToWide(actionCode);
    a.visual = { true, true, fromR, toR, L"AI推荐", false };
    return a;
}

bool FreeCellGame::executeActionCode(const std::string& actionCode) {
    auto arrow = actionCode.find("->");
    if (arrow == std::string::npos) return false;
    std::string src = actionCode.substr(0, arrow);
    std::string dst = actionCode.substr(arrow + 2);
    if (src.size() < 2 || dst.size() < 2) return false;

    if (src[0] == 'C') {
        int i = src[1] - '0';
        if (i < 0 || i >= 4 || !state_.freeCells[i]) return false;
        selected_ = { Zone::FreeCell, i, 0 };
    } else if (src[0] == 'T') {
        int col = src[1] - '0';
        if (col < 0 || col >= 8 || state_.cascades[col].empty()) return false;
        int idx = static_cast<int>(state_.cascades[col].size()) - 1;
        auto colon = src.find(':');
        if (colon != std::string::npos) {
            try { idx = std::stoi(src.substr(colon + 1)); } catch (...) {}
        }
        selected_ = { Zone::Cascade, col, idx };
    } else return false;

    if (dst[0] == 'C') {
        int i = dst[1] - '0';
        if (i >= 0 && i < 4) return tryMoveSelectionTo(Zone::FreeCell, i);
    } else if (dst[0] == 'F') {
        int f = dst[1] - '0';
        if (f >= 0 && f < 4) return tryMoveSelectionTo(Zone::Foundation, f);
    } else if (dst[0] == 'T') {
        int col = dst[1] - '0';
        if (col >= 0 && col < 8) return tryMoveSelectionTo(Zone::Cascade, col);
    }
    return false;
}

} // namespace w7
