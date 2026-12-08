#include "games/spider.hpp"
#include "common/card_renderer.hpp"
#include "common/json_util.hpp"

#include <random>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <unordered_set>

namespace w7 {

SpiderGame::SpiderGame() {
    newGame();
}

void SpiderGame::setMode(int modeIndex) {
    int d = std::clamp(modeIndex, 0, 2);
    if (d != difficulty_) {
        difficulty_ = d;
        newGame();
    }
}

void SpiderGame::newGame() {
    std::vector<Card> deck;
    deck.reserve(104);

    std::vector<Suit> suits;
    if (difficulty_ == 0) {
        suits = { Suit::Spades, Suit::Spades, Suit::Spades, Suit::Spades,
                  Suit::Spades, Suit::Spades, Suit::Spades, Suit::Spades };
    } else if (difficulty_ == 1) {
        suits = { Suit::Spades, Suit::Hearts, Suit::Spades, Suit::Hearts,
                  Suit::Spades, Suit::Hearts, Suit::Spades, Suit::Hearts };
    } else {
        suits = { Suit::Spades, Suit::Hearts, Suit::Clubs, Suit::Diamonds,
                  Suit::Spades, Suit::Hearts, Suit::Clubs, Suit::Diamonds };
    }

    for (Suit s : suits) {
        for (uint8_t r = 1; r <= 13; ++r) {
            deck.push_back(Card{ s, r, false });
        }
    }

    std::random_device rd;
    std::mt19937 rng(rd());
    std::shuffle(deck.begin(), deck.end(), rng);

    state_ = {};
    size_t idx = 0;
    for (int col = 0; col < 10; ++col) {
        int count = (col < 4) ? 6 : 5;
        for (int row = 0; row < count; ++row) {
            Card c = deck[idx++];
            c.faceUp = (row == count - 1);
            state_.tableau[col].push_back(c);
        }
    }

    // 5 stock deals of 10 cards each
    for (int d = 0; d < 5; ++d) {
        std::vector<Card> deal;
        deal.reserve(10);
        for (int col = 0; col < 10; ++col) {
            Card c = deck[idx++];
            c.faceUp = true;
            deal.push_back(c);
        }
        state_.stockDeals.push_back(std::move(deal));
    }

    initialDeal_ = state_;
    undoStack_.clear();
    selCol_ = selIdx_ = -1;
    dragging_ = false;
    dragCards_.clear();
    won_ = false;
    started_ = false;
    elapsedSec_ = 0.0f;
    noticeMsg_.clear();
    noticeTimer_ = 0.0f;
    particles_.clear();
    flights_.clear();
    clearVisualHint();
}

void SpiderGame::restartDeal() {
    state_ = initialDeal_;
    undoStack_.clear();
    selCol_ = selIdx_ = -1;
    dragging_ = false;
    dragCards_.clear();
    won_ = false;
    started_ = false;
    elapsedSec_ = 0.0f;
    noticeMsg_.clear();
    noticeTimer_ = 0.0f;
    particles_.clear();
    flights_.clear();
    clearVisualHint();
}

bool SpiderGame::isCardInFlight(int col, int idx) const {
    for (const auto& f : flights_) {
        if (f.dstCol == col && f.dstIdx == idx) return true;
    }
    return false;
}

void SpiderGame::addFlight(const Card& c, const RectF& from, int dstCol, int dstIdx, float duration) {
    ActiveFlight af;
    af.anim = { c, from, tableauCardRect(dstCol, dstIdx), 0.0f, duration };
    af.dstCol = dstCol;
    af.dstIdx = dstIdx;
    flights_.push_back(af);
}

void SpiderGame::pushUndo() {
    undoStack_.push_back(state_);
    if (undoStack_.size() > 250) undoStack_.erase(undoStack_.begin());
    started_ = true;
    clearVisualHint();
}

void SpiderGame::undo() {
    if (undoStack_.empty()) return;
    state_ = undoStack_.back();
    undoStack_.pop_back();
    selCol_ = selIdx_ = -1;
    dragging_ = false;
    dragCards_.clear();
    flights_.clear();
    won_ = false;
    clearVisualHint();
}

void SpiderGame::updateLayout(float width, float height) {
    viewW_ = std::max(500.0f, width);
    viewH_ = std::max(360.0f, height);

    float availW = viewW_ - 30.0f;
    float availH = viewH_ - 28.0f;
    gapX_ = std::clamp(availW * 0.011f, 6.0f, 18.0f);
    float maxByW = (availW - 9.0f * gapX_) / 10.0f;
    float maxByH = (availH / 3.85f) / 1.38f;
    cardW_ = std::clamp(std::min(maxByW, maxByH) * zoom_, 58.0f, 195.0f);
    cardH_ = cardW_ * 1.38f;
    float totalW = 10.0f * cardW_ + 9.0f * gapX_;
    if (totalW > availW) {
        cardW_ = std::max(54.0f, (availW - 9.0f * gapX_) / 10.0f);
        cardH_ = cardW_ * 1.38f;
        totalW = 10.0f * cardW_ + 9.0f * gapX_;
    }
    marginX_ = (viewW_ - totalW) * 0.5f;
    topY_ = std::clamp(viewH_ * 0.018f, 12.0f, 24.0f);
}

RectF SpiderGame::tableauSlotRect(int col) const {
    return { marginX_ + col * (cardW_ + gapX_), topY_, cardW_, cardH_ };
}

float SpiderGame::colFaceDownDy(int col) const {
    const auto& pile = state_.tableau[col];
    int nDown = 0, nUp = 0;
    for (const auto& c : pile) (c.faceUp ? nUp : nDown)++;
    float bottomReserve = cardH_ + 28.0f;
    float maxH = std::max(150.0f, viewH_ - topY_ - cardH_ - bottomReserve);
    float idealDown = std::min(18.0f, cardH_ * 0.105f);
    float idealUp = std::min(42.0f, cardH_ * 0.255f);
    float needed = nDown * idealDown + std::max(0, nUp - 1) * idealUp;
    if (needed > maxH && needed > 1.0f) return std::max(6.0f, idealDown * (maxH / needed));
    return idealDown;
}

float SpiderGame::colFaceUpDy(int col) const {
    const auto& pile = state_.tableau[col];
    int nDown = 0, nUp = 0;
    for (const auto& c : pile) (c.faceUp ? nUp : nDown)++;
    float bottomReserve = cardH_ + 28.0f;
    float maxH = std::max(150.0f, viewH_ - topY_ - cardH_ - bottomReserve);
    float idealDown = std::min(18.0f, cardH_ * 0.105f);
    float idealUp = std::min(42.0f, cardH_ * 0.255f);
    float needed = nDown * idealDown + std::max(0, nUp - 1) * idealUp;
    if (needed > maxH && needed > 1.0f) return std::max(16.0f, idealUp * (maxH / needed));
    return idealUp;
}

RectF SpiderGame::tableauCardRect(int col, int idx) const {
    float x = marginX_ + col * (cardW_ + gapX_);
    float y = topY_;
    float dDown = colFaceDownDy(col);
    float dUp = colFaceUpDy(col);
    const auto& pile = state_.tableau[col];
    for (int i = 0; i < idx && i < static_cast<int>(pile.size()); ++i) {
        y += pile[i].faceUp ? dUp : dDown;
    }
    return { x, y, cardW_, cardH_ };
}

RectF SpiderGame::stockRect(int dealIdx) const {
    int count = static_cast<int>(state_.stockDeals.size());
    int idx = (dealIdx < 0) ? std::max(0, count - 1) : dealIdx;
    float rightEdge = marginX_ + 10.0f * cardW_ + 9.0f * gapX_;
    float x = rightEdge - cardW_ - idx * 14.0f;
    float y = viewH_ - cardH_ - 14.0f;
    return { x, y, cardW_, cardH_ };
}

RectF SpiderGame::completedRect(int idx) const {
    float x = marginX_ + idx * std::min(26.0f, cardW_ * 0.34f);
    float y = viewH_ - cardH_ - 14.0f;
    return { x, y, cardW_, cardH_ };
}

bool SpiderGame::isDraggableRun(int col, int startIdx) const {
    const auto& pile = state_.tableau[col];
    if (startIdx < 0 || startIdx >= static_cast<int>(pile.size())) return false;
    if (!pile[startIdx].faceUp) return false;
    for (int i = startIdx; i + 1 < static_cast<int>(pile.size()); ++i) {
        if (!pile[i + 1].faceUp) return false;
        if (pile[i].suit != pile[i + 1].suit) return false;
        if (pile[i].rank != pile[i + 1].rank + 1) return false;
    }
    return true;
}

bool SpiderGame::canDropOn(const Card& bottomMoving, int dstCol) const {
    const auto& dst = state_.tableau[dstCol];
    if (dst.empty()) return true;
    return dst.back().faceUp && dst.back().rank == bottomMoving.rank + 1;
}

void SpiderGame::checkAndRemoveCompletedRun(int col) {
    auto& pile = state_.tableau[col];
    if (pile.size() < 13) return;
    int start = static_cast<int>(pile.size()) - 13;
    Suit s = pile[start].suit;
    for (int k = 0; k < 13; ++k) {
        const Card& c = pile[start + k];
        if (!c.faceUp || c.suit != s || c.rank != static_cast<uint8_t>(13 - k)) {
            return;
        }
    }
    // Complete K..A same-suit sequence!
    pile.erase(pile.begin() + start, pile.end());
    state_.completedSuits.push_back(s);
    state_.score += 100;
    if (!pile.empty() && !pile.back().faceUp) {
        pile.back().faceUp = true;
    }
    if (state_.completedSuits.size() == 8 && !won_) {
        won_ = true;
        spawnCelebration();
    }
}

bool SpiderGame::moveRun(int srcCol, int startIdx, int dstCol) {
    if (srcCol == dstCol) return false;
    if (!isDraggableRun(srcCol, startIdx)) return false;
    auto& src = state_.tableau[srcCol];
    if (!canDropOn(src[startIdx], dstCol)) return false;

    pushUndo();
    auto& dst = state_.tableau[dstCol];
    std::vector<RectF> srcRects;
    std::vector<Card> moving(src.begin() + startIdx, src.end());
    for (int i = startIdx; i < static_cast<int>(src.size()); ++i) {
        srcRects.push_back(tableauCardRect(srcCol, i));
    }
    int baseDstIdx = static_cast<int>(dst.size());
    dst.insert(dst.end(), moving.begin(), moving.end());
    src.erase(src.begin() + startIdx, src.end());
    if (!src.empty() && !src.back().faceUp) {
        src.back().faceUp = true;
    }
    state_.moves++;
    state_.score = std::max(0, state_.score - 1);
    size_t completedBefore = state_.completedSuits.size();
    checkAndRemoveCompletedRun(dstCol);
    if (state_.completedSuits.size() == completedBefore) {
        for (size_t i = 0; i < moving.size(); ++i) {
            addFlight(moving[i], srcRects[i], dstCol, baseDstIdx + static_cast<int>(i), 0.15f);
        }
    }
    selCol_ = selIdx_ = -1;
    return true;
}

bool SpiderGame::dealFromStock() {
    if (state_.stockDeals.empty()) return false;
    for (int col = 0; col < 10; ++col) {
        if (state_.tableau[col].empty()) {
            noticeMsg_ = L"蜘蛛纸牌规则：发新牌前所有10列都不能为空！请先向空列移入一张牌。";
            noticeTimer_ = 3.2f;
            return false;
        }
    }
    pushUndo();
    RectF fromStock = stockRect();
    auto deal = state_.stockDeals.back();
    state_.stockDeals.pop_back();
    for (int col = 0; col < 10; ++col) {
        state_.tableau[col].push_back(deal[col]);
        int newIdx = static_cast<int>(state_.tableau[col].size()) - 1;
        size_t completedBefore = state_.completedSuits.size();
        checkAndRemoveCompletedRun(col);
        if (state_.completedSuits.size() == completedBefore) {
            addFlight(deal[col], fromStock, col, newIdx, 0.14f + col * 0.022f);
        }
    }
    state_.moves++;
    selCol_ = selIdx_ = -1;
    return true;
}

void SpiderGame::spawnCelebration() {
    particles_.clear();
    std::mt19937 rng(777);
    std::uniform_real_distribution<float> vx(-260.0f, 260.0f);
    std::uniform_real_distribution<float> vy(-420.0f, -180.0f);
    for (size_t i = 0; i < state_.completedSuits.size(); ++i) {
        RectF r = completedRect(static_cast<int>(i));
        for (int k = 0; k < 3; ++k) {
            CelebrationParticle p;
            p.x = r.centerX();
            p.y = r.centerY();
            p.vx = vx(rng);
            p.vy = vy(rng);
            p.isCard = true;
            p.card = Card{ state_.completedSuits[i], static_cast<uint8_t>(13 - k), true };
            particles_.push_back(p);
        }
    }
}

void SpiderGame::onTick(float dt) {
    if (started_ && !won_) elapsedSec_ += dt;
    for (auto& f : flights_) f.anim.elapsed += dt;
    std::erase_if(flights_, [](const ActiveFlight& f) { return f.anim.finished(); });

    if (noticeTimer_ > 0.0f) {
        noticeTimer_ = std::max(0.0f, noticeTimer_ - dt);
        if (noticeTimer_ == 0.0f) noticeMsg_.clear();
    }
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

bool SpiderGame::onMouseDown(float x, float y, bool leftButton, bool /*rightButton*/) {
    if (won_ || !leftButton) return false;
    clearVisualHint();

    // Check stock click (bottom-right)
    if (!state_.stockDeals.empty()) {
        for (int d = static_cast<int>(state_.stockDeals.size()) - 1; d >= 0; --d) {
            if (stockRect(d).contains(x, y)) {
                dealFromStock();
                return true;
            }
        }
    }

    // Check tableau columns
    for (int col = 0; col < 10; ++col) {
        const auto& pile = state_.tableau[col];
        if (pile.empty()) {
            if (tableauSlotRect(col).contains(x, y)) {
                if (selCol_ >= 0) moveRun(selCol_, selIdx_, col);
                return true;
            }
            continue;
        }
        for (int i = static_cast<int>(pile.size()) - 1; i >= 0; --i) {
            RectF cr = tableauCardRect(col, i);
            if (cr.contains(x, y)) {
                if (selCol_ >= 0 && selCol_ != col) {
                    if (moveRun(selCol_, selIdx_, col)) return true;
                }
                if (isDraggableRun(col, i)) {
                    selCol_ = col;
                    selIdx_ = i;
                    dragging_ = true;
                    dragCol_ = col;
                    dragIdx_ = i;
                    dragCards_.assign(pile.begin() + i, pile.end());
                    dragOffsetX_ = x - cr.x;
                    dragOffsetY_ = y - cr.y;
                    dragMouseX_ = dragStartX_ = x;
                    dragMouseY_ = dragStartY_ = y;
                } else {
                    selCol_ = selIdx_ = -1;
                }
                return true;
            }
        }
    }
    selCol_ = selIdx_ = -1;
    return true;
}

bool SpiderGame::onMouseMove(float x, float y, bool leftDown, bool /*rightDown*/) {
    if (dragging_ && leftDown) {
        dragMouseX_ = x;
        dragMouseY_ = y;
        return true;
    }
    return false;
}

bool SpiderGame::onMouseUp(float x, float y, bool leftButton, bool /*rightButton*/) {
    if (!leftButton || !dragging_) return false;
    dragging_ = false;
    dragCards_.clear();

    if (std::hypot(x - dragStartX_, y - dragStartY_) < 6.0f) {
        return true;
    }

    RectF dropRect{ x - dragOffsetX_, y - dragOffsetY_, cardW_, cardH_ };
    auto overlap = [](const RectF& a, const RectF& b) -> float {
        float ox = std::max(0.0f, std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x));
        float oy = std::max(0.0f, std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y));
        return ox * oy;
    };

    float bestArea = 0.0f;
    int bestCol = -1;
    for (int col = 0; col < 10; ++col) {
        if (col == dragCol_) continue;
        RectF target = state_.tableau[col].empty()
                           ? tableauSlotRect(col)
                           : tableauCardRect(col, static_cast<int>(state_.tableau[col].size()) - 1);
        float a = overlap(dropRect, target);
        if (a > bestArea) {
            bestArea = a;
            bestCol = col;
        }
    }

    if (bestCol >= 0 && bestArea > 150.0f) {
        size_t beforeF = flights_.size();
        if (!moveRun(dragCol_, dragIdx_, bestCol)) {
            selCol_ = selIdx_ = -1;
        } else {
            float dy = std::min(26.0f, cardH_ * 0.22f);
            for (size_t i = beforeF; i < flights_.size(); ++i) {
                flights_[i].anim.from = { dropRect.x, dropRect.y + (i - beforeF) * dy, cardW_, cardH_ };
                flights_[i].anim.duration = 0.085f;
            }
        }
    } else {
        selCol_ = selIdx_ = -1;
    }
    return true;
}

bool SpiderGame::onDoubleClick(float x, float y) {
    if (won_) return false;
    // Double click moves clicked draggable run to best same-suit match if available
    for (int col = 0; col < 10; ++col) {
        const auto& pile = state_.tableau[col];
        for (int i = static_cast<int>(pile.size()) - 1; i >= 0; --i) {
            if (tableauCardRect(col, i).contains(x, y)) {
                if (!isDraggableRun(col, i)) return false;
                const Card& c = pile[i];
                // Prefer same-suit non-empty match
                for (int dst = 0; dst < 10; ++dst) {
                    if (dst != col && !state_.tableau[dst].empty() &&
                        state_.tableau[dst].back().suit == c.suit && canDropOn(c, dst)) {
                        return moveRun(col, i, dst);
                    }
                }
                for (int dst = 0; dst < 10; ++dst) {
                    if (dst != col && !state_.tableau[dst].empty() && canDropOn(c, dst)) {
                        return moveRun(col, i, dst);
                    }
                }
                return false;
            }
        }
    }
    return false;
}

void SpiderGame::render(HDC hdc, float width, float height, float animTime) {
    updateLayout(width, height);
    render::drawGreenFeltBackground(hdc, width, height);

    // 1. Empty slots
    {
        bool anyEmpty = false;
        for (int col = 0; col < 10; ++col) if (state_.tableau[col].empty()) { anyEmpty = true; break; }
        if (anyEmpty) {
            Gdiplus::Graphics g(hdc);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            for (int col = 0; col < 10; ++col) {
                if (state_.tableau[col].empty()) render::drawEmptySlot(g, tableauSlotRect(col));
            }
        }
    }

    // 2. Cached AlphaBlend cards (104 cards in < 1.5ms!)
    for (int col = 0; col < 10; ++col) {
        const auto& pile = state_.tableau[col];
        for (int i = 0; i < static_cast<int>(pile.size()); ++i) {
            if (dragging_ && dragCol_ == col && i >= dragIdx_) break;
            if (isCardInFlight(col, i)) continue;
            bool sel = (!dragging_ && selCol_ == col && i >= selIdx_);
            render::drawCardCached(hdc, pile[i], tableauCardRect(col, i), sel);
        }
    }

    for (size_t i = 0; i < state_.completedSuits.size(); ++i) {
        Card kCard{ state_.completedSuits[i], 13, true };
        render::drawCardCached(hdc, kCard, completedRect(static_cast<int>(i)));
    }

    for (int d = 0; d < static_cast<int>(state_.stockDeals.size()); ++d) {
        Card back{ Suit::Spades, 1, false };
        render::drawCardCached(hdc, back, stockRect(d));
    }

    // Smooth flying cards
    for (const auto& fl : flights_) {
        render::drawCardCached(hdc, fl.anim.card, fl.anim.currentRect(), false, true);
    }

    // Dragging stack
    if (dragging_ && !dragCards_.empty()) {
        float dy = std::min(26.0f, cardH_ * 0.22f);
        for (size_t i = 0; i < dragCards_.size(); ++i) {
            RectF cr{ dragMouseX_ - dragOffsetX_, dragMouseY_ - dragOffsetY_ + i * dy, cardW_, cardH_ };
            render::drawCardCached(hdc, dragCards_[i], cr, false, true);
        }
    }

    // 3. Optional overlays
    if (visualHint_.active || !noticeMsg_.empty()) {
        using namespace Gdiplus;
        Graphics g(hdc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        render::drawHintOverlay(g, visualHint_, animTime);

        if (!noticeMsg_.empty()) {
            float bw = std::min(540.0f, width - 40.0f);
            float bx = (width - bw) * 0.5f;
            float by = viewH_ - cardH_ - 62.0f;
            GraphicsPath p;
            render::addRoundedRectPath(p, bx, by, bw, 36.0f, 8.0f);
            SolidBrush bg(Color(220, 42, 24, 18));
            g.FillPath(&bg, &p);
            Pen pen(Color(220, 255, 190, 80), 1.5f);
            g.DrawPath(&pen, &p);
            FontFamily ff(L"Microsoft YaHei UI");
            Font font(&ff, 13.5f, FontStyleBold, UnitPixel);
            StringFormat sf;
            sf.SetAlignment(StringAlignmentCenter);
            sf.SetLineAlignment(StringAlignmentCenter);
            SolidBrush tb(Color(255, 255, 235, 180));
            g.DrawString(noticeMsg_.c_str(), -1, &font, Gdiplus::RectF(bx, by, bw, 36.0f), &sf, &tb);
        }
    }

    if (won_) {
        std::wostringstream sub;
        sub << L"得分: " << state_.score << L"   步数: " << state_.moves
            << L"   用时: " << static_cast<int>(elapsedSec_) << L"秒\n点击「新游戏」或按 F2 再来一局！";
        render::drawWinBanner(hdc, width, height, L"恭喜通关 · 蜘蛛纸牌胜利！", sub.str(), particles_);
    }
}

std::wstring SpiderGame::statusLeft() const {
    if (difficulty_ == 0) return L"蜘蛛纸牌 (单花色)";
    if (difficulty_ == 1) return L"蜘蛛纸牌 (双花色)";
    return L"蜘蛛纸牌 (四花色)";
}

std::wstring SpiderGame::statusCenter() const {
    std::wostringstream oss;
    oss << L"得分: " << state_.score << L"   步数: " << state_.moves
        << L"   已完成: " << state_.completedSuits.size() << L"/8"
        << L"   余发牌: " << state_.stockDeals.size() << L"轮";
    return oss.str();
}

std::wstring SpiderGame::statusRight() const {
    int sec = static_cast<int>(elapsedSec_);
    std::wostringstream oss;
    oss << L"时间: " << std::setw(2) << std::setfill(L'0') << (sec / 60)
        << L":" << std::setw(2) << std::setfill(L'0') << (sec % 60);
    return oss.str();
}

std::vector<SuggestedAction> SpiderGame::enumerateLegalMoves() const {
    struct ScoredMove {
        int score;
        SuggestedAction act;
    };
    std::vector<ScoredMove> scored;

    // Enumerate 100% of ALL legal draggable runs INCLUDING sub-run splits!
    // (Fixes the bug where splitting a run to complete a K->A or fill an empty column before dealing was missed!)
    for (int src = 0; src < 10; ++src) {
        const auto& sp = state_.tableau[src];
        if (sp.empty()) continue;

        int topRunStart = static_cast<int>(sp.size()) - 1;
        while (topRunStart > 0 && sp[topRunStart - 1].faceUp &&
               sp[topRunStart - 1].suit == sp[topRunStart].suit &&
               sp[topRunStart - 1].rank == sp[topRunStart].rank + 1) {
            --topRunStart;
        }

        // Try every valid draggable starting index from topRunStart..sp.size()-1
        for (int startIdx = topRunStart; startIdx < static_cast<int>(sp.size()); ++startIdx) {
            const Card& moving = sp[startIdx];
            bool isFullRun = (startIdx == topRunStart);
            bool exposesFaceDown = (startIdx > 0 && !sp[startIdx - 1].faceUp);
            bool emptiesCol = (startIdx == 0);

            bool usedEmptyDst = false;
            for (int dst = 0; dst < 10; ++dst) {
                if (src == dst) continue;
                if (!canDropOn(moving, dst)) continue;
                bool dstEmpty = state_.tableau[dst].empty();
                // Moving an entire column onto an empty column is a pure no-op
                if (emptiesCol && dstEmpty) continue;
                // Only need to enumerate the first empty column as target per source slice
                if (dstEmpty && usedEmptyDst) continue;
                if (dstEmpty) usedEmptyDst = true;

                int s = 10;
                if (!dstEmpty) {
                    const Card& dt = state_.tableau[dst].back();
                    if (dt.suit == moving.suit) s += 95;
                    else s += 30;
                } else {
                    // Moving to empty column: high value if exposing hidden card or breaking off blocking tail
                    s += exposesFaceDown ? 65 : (isFullRun ? 28 : 14);
                }
                if (exposesFaceDown) s += 65;
                if (emptiesCol && !dstEmpty) s += 55;
                if (!isFullRun) {
                    // Splitting a same-suit run is only great when uniting onto same suit or filling empty slot
                    if (!dstEmpty && state_.tableau[dst].back().suit == moving.suit) s += 20;
                    else s -= 22;
                }
                // Check if this move directly completes a 13-card K..A suit!
                if (!dstEmpty && state_.tableau[dst].back().suit == moving.suit) {
                    int dstSameLen = 1;
                    for (int k = static_cast<int>(state_.tableau[dst].size()) - 1; k > 0; --k) {
                        const auto& cur = state_.tableau[dst][k];
                        const auto& prv = state_.tableau[dst][k - 1];
                        if (prv.faceUp && prv.suit == cur.suit && prv.rank == cur.rank + 1) dstSameLen++;
                        else break;
                    }
                    int movingLen = static_cast<int>(sp.size()) - startIdx;
                    if (dstSameLen + movingLen >= 13 && sp.back().rank == 1) {
                        s += 500;
                    }
                }

                SuggestedAction a;
                a.valid = true;
                a.actionCode = "T" + std::to_string(src) + ":" + std::to_string(startIdx) + "->T" + std::to_string(dst);
                int count = static_cast<int>(sp.size()) - startIdx;
                a.summary = L"把第 " + std::to_wstring(src + 1) + L" 列的 " + utf8ToWide(moving.shortCode()) +
                            (count > 1 ? (L" 等" + std::to_wstring(count) + L"张") : L"") +
                            L" 移到第 " + std::to_wstring(dst + 1) + L" 列" +
                            (dstEmpty ? L"（空列）" : (L"（接在 " + utf8ToWide(state_.tableau[dst].back().shortCode()) + L" 下）"));
                RectF dstRc = dstEmpty
                                  ? tableauSlotRect(dst)
                                  : tableauCardRect(dst, static_cast<int>(state_.tableau[dst].size()) - 1);
                a.visual = { true, true, tableauCardRect(src, startIdx), dstRc, L"推荐移动", false };
                scored.push_back({ s, a });
            }
        }
    }

    std::sort(scored.begin(), scored.end(), [](const ScoredMove& a, const ScoredMove& b) {
        return a.score > b.score;
    });

    std::vector<SuggestedAction> out;
    for (size_t i = 0; i < std::min<size_t>(scored.size(), 28); ++i) {
        out.push_back(scored[i].act);
    }

    bool anyEmpty = false;
    for (int col = 0; col < 10; ++col) if (state_.tableau[col].empty()) anyEmpty = true;
    if (!state_.stockDeals.empty() && !anyEmpty) {
        SuggestedAction d;
        d.valid = true;
        d.actionCode = "DEAL";
        d.summary = L"点击右下角牌堆，向全部10列各发一张新牌";
        d.visual = { true, false, stockRect(), {}, L"发新一轮牌", false };
        out.push_back(d);
    }
    return out;
}

SuggestedAction SpiderGame::computeLocalHint() {
    auto session = createAIToolSession();
    session->runDeepSolverJson(3000);
    int best = session->bestSolverMoveId();
    if (best >= 0 && best < static_cast<int>(session->legalMoves().size())) {
        return session->legalMoves()[best];
    }
    auto moves = enumerateLegalMoves();
    if (moves.empty()) {
        return { false, "", L"当前已无合法走法，可按 Ctrl+Z 撤销或开新局。", {} };
    }
    return moves.front();
}

std::shared_ptr<AIToolSession> SpiderGame::createAIToolSession() const {
    class SpiderToolSession : public AIToolSession {
    public:
        SpiderGame simGame;
        int bestMoveId = -1;
        std::string bestSummary;

        explicit SpiderToolSession(const SpiderGame& src) {
            simGame = src;
            simGame.flights_.clear();
            simGame.undoStack_.clear();
            legalMoves_ = simGame.enumerateLegalMoves();
        }

        static int evalState(const State& st) {
            int score = static_cast<int>(st.completedSuits.size()) * 1200;
            int emptyCols = 0;
            int hidden = 0;
            int sameSuitLinks = 0;
            int mixedBreaks = 0;

            for (const auto& col : st.tableau) {
                if (col.empty()) { emptyCols++; continue; }
                for (size_t i = 0; i < col.size(); ++i) {
                    if (!col[i].faceUp) { hidden++; continue; }
                    if (i > 0 && col[i - 1].faceUp) {
                        if (col[i - 1].rank == col[i].rank + 1) {
                            if (col[i - 1].suit == col[i].suit) sameSuitLinks++;
                            else mixedBreaks++;
                        } else {
                            mixedBreaks += 2;
                        }
                    }
                }
            }
            score += sameSuitLinks * 42;
            score += emptyCols * 110;
            score -= hidden * 36;
            score -= mixedBreaks * 16;
            score -= static_cast<int>(st.stockDeals.size()) * 8;
            return score;
        }

        static uint64_t hashState(const State& st) {
            uint64_t h = 1469598103934665603ULL;
            auto mix = [&](uint64_t v) { h ^= v; h *= 1099511628211ULL; };
            mix(st.completedSuits.size());
            mix(st.stockDeals.size());
            for (int c = 0; c < 10; ++c) {
                mix(0x100 + c);
                for (const auto& card : st.tableau[c]) {
                    mix((static_cast<uint64_t>(card.suit) << 6) | (card.rank << 1) | (card.faceUp ? 1 : 0));
                }
            }
            return h;
        }

        std::string getEngineCodeAndRulesUtf8() const override {
            return
                "=== Win7 蜘蛛纸牌 (Spider) C++20 底层引擎规则 ===\n"
                "1. 只有同花色连续递减序列 (isDraggableRun) 才能一起拖动，允许拆分序列的任意后缀；\n"
                "2. canDropOn(c, dst): dst为空 或 dst.back().rank == c.rank + 1（任意花色均可落牌，但同花色才能继续整体拖动）；\n"
                "3. 自动收套规则 checkAndRemoveCompletedRun(col): 仅当一列末尾连续13张为同花色 K..A 时，引擎自动瞬间收走（无需也无法手动收套！若 K..A 下方还压着其他牌，必须先移开下方的牌暴露出 A 才会触发自动收套）；\n"
                "4. dealFromStock(): 发新一轮10张牌前，全部10列都不能为空！若有空列必须先移入任意牌填满；\n"
                "5. 高胜率战略：优先凑同花色长顺、优先翻开暗牌、尽快腾出空列作为中转站、发牌前先耗尽有益整理步。";
        }

        std::string getBoardStateJson() const override {
            std::ostringstream oss;
            oss << "{\"game\":\"Spider\",\"difficulty\":" << simGame.difficulty_
                << ",\"completed_suits\":" << simGame.state_.completedSuits.size()
                << ",\"stock_deals_left\":" << simGame.state_.stockDeals.size()
                << ",\"score\":" << simGame.state_.score
                << ",\"tableau\":[";
            for (int c = 0; c < 10; ++c) {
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
            SpiderGame copy = simGame;
            int beforeEval = evalState(copy.state_);
            int beforeCompleted = static_cast<int>(copy.state_.completedSuits.size());
            int executed = 0;
            for (int mid : moveIds) {
                auto moves = copy.enumerateLegalMoves();
                if (mid < 0 || mid >= static_cast<int>(moves.size())) break;
                if (!copy.executeActionCode(moves[mid].actionCode)) break;
                executed++;
            }
            int afterEval = evalState(copy.state_);
            int completedDelta = static_cast<int>(copy.state_.completedSuits.size()) - beforeCompleted;
            std::ostringstream oss;
            oss << "{\"executed_steps\":" << executed
                << ",\"eval_before\":" << beforeEval
                << ",\"eval_after\":" << afterEval
                << ",\"eval_delta\":" << (afterEval - beforeEval)
                << ",\"completed_suits_delta\":" << completedDelta
                << ",\"won\":" << (copy.isWon() ? "true" : "false") << "}";
            return oss.str();
        }

        std::string runDeepSolverJson(int maxNodes) override {
            if (legalMoves_.empty()) {
                bestMoveId = -1;
                bestSummary = "当前无合法走法";
                return "{\"found\":false,\"reason\":\"no_legal_moves\"}";
            }

            struct Node {
                SpiderGame g;
                int firstMoveId = -1;
                int score = 0;
            };

            std::unordered_set<uint64_t> visited;
            visited.insert(hashState(simGame.state_));

            std::vector<Node> beam;
            int nodesExplored = 0;
            int bestScore = -1000000;
            int bestFirst = 0;

            for (int i = 0; i < static_cast<int>(legalMoves_.size()); ++i) {
                SpiderGame nxt = simGame;
                if (!nxt.executeActionCode(legalMoves_[i].actionCode)) continue;
                uint64_t h = hashState(nxt.state_);
                if (!visited.insert(h).second) continue;
                int sc = evalState(nxt.state_);
                // Avoid dealing early if non-deal moves improve board
                if (legalMoves_[i].actionCode == "DEAL") sc -= 45;
                if (nxt.isWon()) sc += 100000;
                if (sc > bestScore) { bestScore = sc; bestFirst = i; }
                beam.push_back({ std::move(nxt), i, sc });
                nodesExplored++;
            }

            for (int depth = 2; depth <= 4 && !beam.empty() && nodesExplored < maxNodes; ++depth) {
                std::sort(beam.begin(), beam.end(), [](const Node& a, const Node& b) { return a.score > b.score; });
                if (beam.size() > 22) beam.resize(22);
                std::vector<Node> nextBeam;
                for (const auto& cur : beam) {
                    if (nodesExplored >= maxNodes) break;
                    auto moves = cur.g.enumerateLegalMoves();
                    for (size_t m = 0; m < std::min<size_t>(moves.size(), 9); ++m) {
                        if (moves[m].actionCode == "DEAL") continue; // Don't explore random hidden deals deep in beam
                        SpiderGame nxt = cur.g;
                        if (!nxt.executeActionCode(moves[m].actionCode)) continue;
                        uint64_t h = hashState(nxt.state_);
                        if (!visited.insert(h).second) continue;
                        int sc = evalState(nxt.state_) - depth * 4;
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

    return std::make_shared<SpiderToolSession>(*this);
}

std::string SpiderGame::serializeStateForAI() const {
    std::ostringstream oss;
    const char* diffStr = (difficulty_ == 0) ? "单花色" : (difficulty_ == 1 ? "双花色" : "四花色");
    oss << "游戏: Windows 7 蜘蛛纸牌 (" << diffStr << ")\n";
    oss << "得分: " << state_.score << ", 步数: " << state_.moves
        << ", 已完成套数: " << state_.completedSuits.size() << "/8"
        << ", 剩余发牌轮数: " << state_.stockDeals.size() << "\n";
    oss << "桌面10列(T0..T9，暗牌以(N张暗牌)简写，明牌附带索引):\n";
    for (int col = 0; col < 10; ++col) {
        const auto& pile = state_.tableau[col];
        oss << "  T" << col << ": ";
        if (pile.empty()) {
            oss << "[空]";
        } else {
            int nDown = 0;
            for (const auto& c : pile) if (!c.faceUp) nDown++;
            if (nDown > 0) oss << "(" << nDown << "暗牌) ";
            for (size_t i = 0; i < pile.size(); ++i) {
                if (!pile[i].faceUp) continue;
                oss << "[" << i << "]" << pile[i].shortCode() << " ";
            }
        }
        oss << "\n";
    }

    auto legal = enumerateLegalMoves();
    oss << "候选合法动作代码 (请从中选择战略最优一步，并在末尾单独一行输出 `ACTION: <动作代码>`):\n";
    for (const auto& m : legal) {
        oss << "  - " << m.actionCode << " (" << wideToUtf8(m.summary) << ")\n";
    }
    return oss.str();
}

std::optional<SuggestedAction> SpiderGame::resolveActionCode(const std::string& actionCode) {
    auto legal = enumerateLegalMoves();
    for (const auto& m : legal) {
        if (m.actionCode == actionCode) return m;
    }
    // Parse manually in case AI chose a valid sub-run not in top 14
    if (actionCode == "DEAL" && !state_.stockDeals.empty()) {
        SuggestedAction d;
        d.valid = true;
        d.actionCode = "DEAL";
        d.summary = L"发新一轮10张牌";
        d.visual = { true, false, stockRect(), {}, L"发新牌", false };
        return d;
    }
    auto arrow = actionCode.find("->");
    if (arrow != std::string::npos) {
        std::string src = actionCode.substr(0, arrow);
        std::string dst = actionCode.substr(arrow + 2);
        if (src.size() >= 2 && src[0] == 'T' && dst.size() >= 2 && dst[0] == 'T') {
            int sc = src[1] - '0';
            int dc = dst[1] - '0';
            if (sc >= 0 && sc < 10 && dc >= 0 && dc < 10 && !state_.tableau[sc].empty()) {
                int idx = static_cast<int>(state_.tableau[sc].size()) - 1;
                auto colon = src.find(':');
                if (colon != std::string::npos) {
                    try { idx = std::stoi(src.substr(colon + 1)); } catch (...) {}
                }
                if (isDraggableRun(sc, idx) && canDropOn(state_.tableau[sc][idx], dc)) {
                    SuggestedAction a;
                    a.valid = true;
                    a.actionCode = "T" + std::to_string(sc) + ":" + std::to_string(idx) + "->T" + std::to_string(dc);
                    a.summary = L"第 " + std::to_wstring(sc + 1) + L" 列移至第 " + std::to_wstring(dc + 1) + L" 列";
                    RectF dstRc = state_.tableau[dc].empty()
                                      ? tableauSlotRect(dc)
                                      : tableauCardRect(dc, static_cast<int>(state_.tableau[dc].size()) - 1);
                    a.visual = { true, true, tableauCardRect(sc, idx), dstRc, L"AI推荐", false };
                    return a;
                }
            }
        }
    }
    return std::nullopt;
}

bool SpiderGame::executeActionCode(const std::string& actionCode) {
    auto resolved = resolveActionCode(actionCode);
    std::string code = resolved ? resolved->actionCode : actionCode;
    if (code == "DEAL") return dealFromStock();
    auto arrow = code.find("->");
    if (arrow == std::string::npos) return false;
    std::string src = code.substr(0, arrow);
    std::string dst = code.substr(arrow + 2);
    if (src.size() < 2 || src[0] != 'T' || dst.size() < 2 || dst[0] != 'T') return false;
    int sc = src[1] - '0';
    int dc = dst[1] - '0';
    if (sc < 0 || sc >= 10 || dc < 0 || dc >= 10 || state_.tableau[sc].empty()) return false;
    int idx = static_cast<int>(state_.tableau[sc].size()) - 1;
    auto colon = src.find(':');
    if (colon != std::string::npos) {
        try { idx = std::stoi(src.substr(colon + 1)); } catch (...) {}
    }
    return moveRun(sc, idx, dc);
}

} // namespace w7
