#pragma once

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <memory>
#include <string>
#include <vector>
#include <optional>
#include "common/types.hpp"
#include "common/ai_client.hpp"

namespace w7 {

// Thread-safe engine tool session bound to a frozen snapshot of the current game state.
// Allows DeepSeek-V4.1-Flash-1017 to inspect C++20 engine rules/code, list 100% of legal moves,
// simulate candidate move sequences in memory, invoke the built-in C++20 deep solver, and commit a validated move_id.
class AIToolSession {
public:
    virtual ~AIToolSession() = default;

    // Static tool schemas exposed to DeepSeek Function Calling
    static std::vector<AIToolDef> toolDefinitions();

    // Execute one tool call from DeepSeek and return JSON string
    std::string executeTool(const std::string& toolName, const std::string& argsJson);

    // Direct access to the enumerated legal moves (indexed by move_id 0..N-1)
    const std::vector<SuggestedAction>& legalMoves() const { return legalMoves_; }

    // Run C++20 deep solver directly (also used by local smart hint & fallback!)
    virtual std::string runDeepSolverJson(int maxNodes) = 0;
    virtual int bestSolverMoveId() const = 0;
    virtual std::string bestSolverSummaryUtf8() const = 0;

protected:
    std::vector<SuggestedAction> legalMoves_;

    virtual std::string getEngineCodeAndRulesUtf8() const = 0;
    virtual std::string getBoardStateJson() const = 0;
    virtual std::string simulateMovesJson(const std::vector<int>& moveIds) const = 0;
};

class IGame {
public:
    virtual ~IGame() = default;

    virtual GameKind kind() const = 0;
    virtual std::wstring displayName() const = 0;

    virtual void newGame() = 0;
    virtual void restartDeal() = 0;
    virtual bool canUndo() const = 0;
    virtual void undo() = 0;

    virtual std::vector<std::wstring> modeNames() const = 0;
    virtual int currentMode() const = 0;
    virtual void setMode(int modeIndex) = 0;

    virtual void setZoom(float zoom) { zoom_ = std::clamp(zoom, 0.70f, 1.50f); }
    float zoom() const { return zoom_; }

    virtual void updateLayout(float width, float height) = 0;
    virtual void render(HDC hdc, float width, float height, float animTime) = 0;
    virtual void onTick(float dt) = 0;
    virtual bool isAnimating() const { return visualHint_.active || isWon(); }

    virtual bool onMouseDown(float x, float y, bool leftButton, bool rightButton) = 0;
    virtual bool onMouseMove(float x, float y, bool leftDown, bool rightDown) = 0;
    virtual bool onMouseUp(float x, float y, bool leftButton, bool rightButton) = 0;
    virtual bool onDoubleClick(float x, float y) = 0;
    virtual bool onMiddleDown(float x, float y) { (void)x; (void)y; return false; }
    virtual bool onMiddleUp(float x, float y) { (void)x; (void)y; return false; }

    virtual bool isWon() const = 0;
    virtual bool isLost() const { return false; }
    virtual bool canAutoComplete() const { return false; }
    virtual bool stepAutoComplete() { return false; }

    virtual std::wstring statusLeft() const = 0;
    virtual std::wstring statusCenter() const = 0;
    virtual std::wstring statusRight() const = 0;

    // Local C++20 deep solver hint (instant, offline, high win-rate)
    virtual SuggestedAction computeLocalHint() = 0;

    // Create a thread-safe tool session snapshot for DeepSeek Function Calling!
    virtual std::shared_ptr<AIToolSession> createAIToolSession() const = 0;

    // Legacy text summary fallback
    virtual std::string serializeStateForAI() const = 0;

    // Resolve and execute an engine action code
    virtual std::optional<SuggestedAction> resolveActionCode(const std::string& actionCode) = 0;
    virtual bool executeActionCode(const std::string& actionCode) = 0;

    virtual void setVisualHint(const BoardHintVisual& hint) { visualHint_ = hint; }
    virtual void clearVisualHint() { visualHint_ = {}; }
    const BoardHintVisual& visualHint() const { return visualHint_; }

protected:
    BoardHintVisual visualHint_{};
    float zoom_ = 1.0f;
};

} // namespace w7
