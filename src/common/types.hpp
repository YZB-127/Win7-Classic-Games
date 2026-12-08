#pragma once

#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>
#include <optional>
#include <algorithm>
#include <cmath>

namespace w7 {

enum class GameKind : int {
    Lobby = 0,
    Solitaire = 1,
    Spider = 2,
    FreeCell = 3,
    Minesweeper = 4
};

enum class Suit : uint8_t {
    Spades = 0,   // ♠ (black)
    Hearts = 1,   // ♥ (red)
    Clubs = 2,    // ♣ (black)
    Diamonds = 3  // ♦ (red)
};

struct Card {
    Suit suit = Suit::Spades;
    uint8_t rank = 1; // 1 = A, 2..10, 11 = J, 12 = Q, 13 = K
    bool faceUp = false;

    bool isRed() const noexcept {
        return suit == Suit::Hearts || suit == Suit::Diamonds;
    }

    bool sameColor(const Card& other) const noexcept {
        return isRed() == other.isRed();
    }

    std::string rankStr() const {
        switch (rank) {
            case 1:  return "A";
            case 11: return "J";
            case 12: return "Q";
            case 13: return "K";
            default: return std::to_string(rank);
        }
    }

    std::wstring rankWStr() const {
        switch (rank) {
            case 1:  return L"A";
            case 11: return L"J";
            case 12: return L"Q";
            case 13: return L"K";
            default: return std::to_wstring(rank);
        }
    }

    std::string suitAscii() const {
        switch (suit) {
            case Suit::Spades:   return "S";
            case Suit::Hearts:   return "H";
            case Suit::Clubs:    return "C";
            case Suit::Diamonds: return "D";
        }
        return "?";
    }

    std::string suitUtf8() const {
        switch (suit) {
            case Suit::Spades:   return "\xE2\x99\xA0"; // ♠
            case Suit::Hearts:   return "\xE2\x99\xA5"; // ♥
            case Suit::Clubs:    return "\xE2\x99\xA3"; // ♣
            case Suit::Diamonds: return "\xE2\x99\xA6"; // ♦
        }
        return "?";
    }

    std::wstring suitWChar() const {
        switch (suit) {
            case Suit::Spades:   return L"\u2660";
            case Suit::Hearts:   return L"\u2665";
            case Suit::Clubs:    return L"\u2663";
            case Suit::Diamonds: return L"\u2666";
        }
        return L"?";
    }

    std::string shortCode() const {
        if (!faceUp) return "??";
        return suitUtf8() + rankStr();
    }

    std::string asciiCode() const {
        if (!faceUp) return "XX";
        return suitAscii() + rankStr();
    }
};

struct RectF {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    bool contains(float px, float py) const noexcept {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }

    float centerX() const noexcept { return x + w * 0.5f; }
    float centerY() const noexcept { return y + h * 0.5f; }
};

// Visual hint overlay drawn on the game board
struct BoardHintVisual {
    bool active = false;
    bool hasTarget = false;
    RectF fromRect{};
    RectF toRect{};
    std::wstring label;
    bool isDanger = false; // e.g. mine flag vs safe reveal
};

// A machine-actionable move suggestion (used by both local hint & DeepSeek AI)
struct SuggestedAction {
    bool valid = false;
    std::string actionCode;   // e.g. "T3->F0", "W->T5", "DEAL", "REVEAL 4 7", "FLAG 2 3"
    std::wstring summary;     // Human-readable Chinese description
    BoardHintVisual visual{};
};

// UTF-8 <-> UTF-16 helpers using native Win32 MultiByteToWideChar / WideCharToMultiByte
inline std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

inline std::string wideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

// Celebration confetti/card particle
struct CelebrationParticle {
    float x = 0, y = 0;
    float vx = 0, vy = 0;
    float angle = 0, vAngle = 0;
    Card card{};
    uint32_t color = 0xFFFFD700;
    bool isCard = true;
};

} // namespace w7
