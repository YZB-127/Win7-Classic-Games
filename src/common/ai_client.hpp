#pragma once

#include <string>
#include <vector>
#include <functional>
#include <mutex>

namespace w7 {

struct AIConfig {
    std::string apiKey;
    std::string baseUrl = "https://api.deepseek.com";
    std::string model = "deepseek-flash-1017";
    bool enableThinking = false;
    int timeoutMs = 40000;
};

struct AIToolDef {
    std::string name;
    std::string description;
    std::string parametersJsonSchema; // Raw JSON object schema string
};

struct AIToolTrace {
    std::string toolName;
    std::string summary;
};

struct AIResponse {
    bool ok = false;
    int httpStatus = 0;
    std::string content;          // Clean human-readable Chinese explanation (no raw ACTION tags)
    std::string reasoning;        // Optional reasoning_content
    int committedMoveId = -1;     // Validated move_id chosen via commit_move tool or MOVE_ID tag
    std::string actionCode;       // Resolved engine action code (e.g., "T3:2->T5", "REVEAL 4 4")
    std::string errorMessage;
    std::string effectiveModel;
    std::vector<AIToolTrace> toolTraces;
};

// Callback invoked when DeepSeek calls a tool: (toolName, argsJson) -> resultJson
using AIToolExecutor = std::function<std::string(const std::string& toolName, const std::string& argsJson)>;

class DeepSeekClient {
public:
    DeepSeekClient();
    ~DeepSeekClient();

    void loadConfig();
    void saveConfig() const;

    AIConfig config() const;
    void setConfig(const AIConfig& cfg);
    bool hasApiKey() const;

    // Simple single-turn chat (used for fast 1-RTT hints, connection test, or fallback)
    AIResponse askSync(const std::string& systemPrompt,
                       const std::string& userPrompt,
                       int maxTokens = 700) const;

    // Multi-turn native OpenAI Tool Calling loop (used for deep analysis & custom Q&A)
    AIResponse askWithToolsSync(const std::string& systemPrompt,
                                const std::string& userPrompt,
                                const std::vector<AIToolDef>& tools,
                                const AIToolExecutor& executor,
                                int maxRounds = 4,
                                int maxTokens = 650) const;

    // Helpers
    static std::string extractActionCode(const std::string& text);
    static int extractMoveId(const std::string& text);
    static std::string stripProtocolLines(const std::string& text);
    static std::wstring configFilePath();

private:
    mutable std::mutex mtx_;
    AIConfig cfg_;

    // Persistent WinHTTP session & host connection cache for Keep-Alive TLS reuse (eliminates ~300ms handshake per call!)
    mutable std::mutex httpMtx_;
    mutable void* hSession_ = nullptr;
    mutable void* hConnect_ = nullptr;
    mutable std::wstring cachedHost_;
    mutable uint16_t cachedPort_ = 0;

    void resetHttpPoolLocked() const;

    struct RawHttpResult {
        bool transportOk = false;
        int httpStatus = 0;
        std::string body;
        std::string errorMessage;
        std::string effectiveModel;
    };

    RawHttpResult postChatCompletions(const AIConfig& cfg,
                                      const std::string& modelOverride,
                                      const std::string& messagesArrayJson,
                                      const std::string& toolsArrayJson,
                                      int maxTokens,
                                      bool allowThinkingParam) const;
};

} // namespace w7
