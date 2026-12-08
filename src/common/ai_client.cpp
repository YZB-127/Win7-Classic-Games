#include "common/ai_client.hpp"
#include "common/json_util.hpp"
#include "common/types.hpp"

#include <windows.h>
#include <winhttp.h>
#include <sstream>
#include <algorithm>

namespace w7 {

namespace {

std::string trim(std::string s) {
    auto notSpace = [](unsigned char ch) { return ch > ' '; };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
    s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
    return s;
}

std::string readIniString(const std::wstring& path, const wchar_t* section, const wchar_t* key, const std::string& defVal) {
    wchar_t buf[2048]{};
    std::wstring wDef = utf8ToWide(defVal);
    GetPrivateProfileStringW(section, key, wDef.c_str(), buf, static_cast<DWORD>(std::size(buf)), path.c_str());
    return trim(wideToUtf8(buf));
}

std::string buildToolsJson(const std::vector<AIToolDef>& tools) {
    if (tools.empty()) return {};
    std::ostringstream oss;
    oss << "[";
    for (size_t i = 0; i < tools.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"type\":\"function\",\"function\":{"
            << "\"name\":\"" << json::escape(tools[i].name) << "\","
            << "\"description\":\"" << json::escape(tools[i].description) << "\","
            << "\"parameters\":" << tools[i].parametersJsonSchema
            << "}}";
    }
    oss << "]";
    return oss.str();
}

} // namespace

DeepSeekClient::DeepSeekClient() {
    loadConfig();
}

DeepSeekClient::~DeepSeekClient() {
    std::lock_guard lock(httpMtx_);
    resetHttpPoolLocked();
}

void DeepSeekClient::resetHttpPoolLocked() const {
    if (hConnect_) {
        WinHttpCloseHandle(static_cast<HINTERNET>(hConnect_));
        hConnect_ = nullptr;
    }
    if (hSession_) {
        WinHttpCloseHandle(static_cast<HINTERNET>(hSession_));
        hSession_ = nullptr;
    }
    cachedHost_.clear();
    cachedPort_ = 0;
}

std::wstring DeepSeekClient::configFilePath() {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring p(exePath);
    auto slash = p.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        p = p.substr(0, slash + 1);
    }
    return p + L"ai_config.ini";
}

void DeepSeekClient::loadConfig() {
    std::lock_guard lock(mtx_);
    std::wstring path = configFilePath();

    AIConfig c;
    c.apiKey = readIniString(path, L"DeepSeek", L"ApiKey", "");
    c.baseUrl = readIniString(path, L"DeepSeek", L"BaseUrl", "https://api.deepseek.com");
    c.model = readIniString(path, L"DeepSeek", L"Model", "deepseek-flash-1017");
    std::string think = readIniString(path, L"DeepSeek", L"EnableThinking", "0");
    c.enableThinking = (think == "1" || think == "true");

    if (c.apiKey.empty()) {
        wchar_t envBuf[512]{};
        DWORD n = GetEnvironmentVariableW(L"DEEPSEEK_API_KEY", envBuf, static_cast<DWORD>(std::size(envBuf)));
        if (n > 0 && n < std::size(envBuf)) {
            c.apiKey = trim(wideToUtf8(envBuf));
        }
    }
    if (c.baseUrl.empty()) c.baseUrl = "https://api.deepseek.com";
    if (c.model.empty()) c.model = "deepseek-flash-1017";
    cfg_ = std::move(c);
}

void DeepSeekClient::saveConfig() const {
    AIConfig c = config();
    std::wstring path = configFilePath();
    WritePrivateProfileStringW(L"DeepSeek", L"ApiKey", utf8ToWide(c.apiKey).c_str(), path.c_str());
    WritePrivateProfileStringW(L"DeepSeek", L"BaseUrl", utf8ToWide(c.baseUrl).c_str(), path.c_str());
    WritePrivateProfileStringW(L"DeepSeek", L"Model", utf8ToWide(c.model).c_str(), path.c_str());
    WritePrivateProfileStringW(L"DeepSeek", L"EnableThinking", c.enableThinking ? L"1" : L"0", path.c_str());
}

AIConfig DeepSeekClient::config() const {
    std::lock_guard lock(mtx_);
    return cfg_;
}

void DeepSeekClient::setConfig(const AIConfig& cfg) {
    {
        std::lock_guard lock(mtx_);
        cfg_ = cfg;
        cfg_.apiKey = trim(cfg_.apiKey);
        cfg_.baseUrl = trim(cfg_.baseUrl);
        cfg_.model = trim(cfg_.model);
        if (cfg_.baseUrl.empty()) cfg_.baseUrl = "https://api.deepseek.com";
        if (cfg_.model.empty()) cfg_.model = "deepseek-flash-1017";
    }
    saveConfig();
}

bool DeepSeekClient::hasApiKey() const {
    std::lock_guard lock(mtx_);
    return !cfg_.apiKey.empty();
}

std::string DeepSeekClient::extractActionCode(const std::string& text) {
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        std::string t = trim(line);
        auto pos = t.find("ACTION:");
        if (pos != std::string::npos) {
            std::string code = trim(t.substr(pos + 7));
            while (!code.empty() && (code.front() == '`' || code.front() == '*' || code.front() == '['))
                code.erase(code.begin());
            while (!code.empty() && (code.back() == '`' || code.back() == '*' || code.back() == ']'))
                code.pop_back();
            code = trim(code);
            if (!code.empty() && code != "NONE") return code;
        }
    }
    return {};
}

int DeepSeekClient::extractMoveId(const std::string& text) {
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        std::string t = trim(line);
        auto pos = t.find("MOVE_ID:");
        if (pos != std::string::npos) {
            std::string rest = trim(t.substr(pos + 8));
            while (!rest.empty() && !std::isdigit(static_cast<unsigned char>(rest.front())) && rest.front() != '-')
                rest.erase(rest.begin());
            try {
                if (!rest.empty()) return std::stoi(rest);
            } catch (...) {}
        }
    }
    return -1;
}

std::string DeepSeekClient::stripProtocolLines(const std::string& text) {
    std::istringstream iss(text);
    std::ostringstream oss;
    std::string line;
    bool first = true;
    while (std::getline(iss, line)) {
        std::string t = trim(line);
        if (t.find("ACTION:") != std::string::npos || t.find("MOVE_ID:") != std::string::npos) {
            continue;
        }
        // Strip raw markdown bold asterisks for cleaner native UI display
        std::string clean;
        clean.reserve(line.size());
        for (size_t i = 0; i < line.size(); ++i) {
            if (i + 1 < line.size() && line[i] == '*' && line[i + 1] == '*') {
                ++i;
                continue;
            }
            if (line[i] == '`') continue;
            clean.push_back(line[i]);
        }
        if (!first) oss << "\n";
        oss << clean;
        first = false;
    }
    return trim(oss.str());
}

DeepSeekClient::RawHttpResult DeepSeekClient::postChatCompletions(
    const AIConfig& cfg,
    const std::string& modelOverride,
    const std::string& messagesArrayJson,
    const std::string& toolsArrayJson,
    int maxTokens,
    bool allowThinkingParam) const {
    RawHttpResult out;
    out.effectiveModel = modelOverride;

    std::string fullUrl = cfg.baseUrl;
    while (!fullUrl.empty() && fullUrl.back() == '/') fullUrl.pop_back();
    if (fullUrl.find("/chat/completions") == std::string::npos) {
        if (fullUrl.ends_with("/v1")) fullUrl += "/chat/completions";
        else fullUrl += "/v1/chat/completions";
    }

    std::wstring wUrl = utf8ToWide(fullUrl);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256]{};
    wchar_t pathBuf[1024]{};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(hostBuf));
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuf));

    if (!WinHttpCrackUrl(wUrl.c_str(), static_cast<DWORD>(wUrl.size()), 0, &uc)) {
        out.errorMessage = "API Base URL 格式无效: " + cfg.baseUrl;
        return out;
    }

    // Reuse persistent Keep-Alive WinHTTP session & TLS connection to same host:port!
    std::lock_guard httpLock(httpMtx_);
    if (!hSession_) {
        hSession_ = WinHttpOpen(L"Win7ClassicGames/2.1",
                                WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession_) {
            out.errorMessage = "WinHTTP 初始化失败 (错误码 " + std::to_string(GetLastError()) + ")";
            return out;
        }
        WinHttpSetTimeouts(static_cast<HINTERNET>(hSession_), 8000, 8000, cfg.timeoutMs, cfg.timeoutMs);
    }

    std::wstring hostStr(uc.lpszHostName);
    if (!hConnect_ || cachedHost_ != hostStr || cachedPort_ != uc.nPort) {
        if (hConnect_) {
            WinHttpCloseHandle(static_cast<HINTERNET>(hConnect_));
            hConnect_ = nullptr;
        }
        hConnect_ = WinHttpConnect(static_cast<HINTERNET>(hSession_), uc.lpszHostName, uc.nPort, 0);
        if (!hConnect_) {
            DWORD err = GetLastError();
            out.errorMessage = "无法连接到服务器 (错误码 " + std::to_string(err) + ")";
            return out;
        }
        cachedHost_ = hostStr;
        cachedPort_ = uc.nPort;
    }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(static_cast<HINTERNET>(hConnect_), L"POST", uc.lpszUrlPath,
                                            nullptr, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        DWORD err = GetLastError();
        resetHttpPoolLocked();
        out.errorMessage = "创建 HTTP 请求失败 (错误码 " + std::to_string(err) + ")";
        return out;
    }

    std::ostringstream body;
    body << "{"
         << "\"model\":\"" << json::escape(modelOverride) << "\","
         << "\"temperature\":0.15,"
         << "\"max_tokens\":" << maxTokens << ","
         << "\"stream\":false,";
    if (allowThinkingParam && !cfg.enableThinking) {
        body << "\"thinking\":{\"type\":\"disabled\"},";
    }
    if (!toolsArrayJson.empty()) {
        body << "\"tools\":" << toolsArrayJson << ",\"tool_choice\":\"auto\",";
    }
    body << "\"messages\":" << messagesArrayJson << "}";
    std::string payload = body.str();

    std::wstring headers = L"Content-Type: application/json\r\nConnection: keep-alive\r\nAuthorization: Bearer " +
                           utf8ToWide(cfg.apiKey) + L"\r\n";

    BOOL sent = WinHttpSendRequest(
        hRequest, headers.c_str(), static_cast<DWORD>(headers.size()),
        payload.data(), static_cast<DWORD>(payload.size()),
        static_cast<DWORD>(payload.size()), 0);

    if (!sent || !WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hRequest);
        resetHttpPoolLocked();
        out.errorMessage = "网络请求失败或超时 (WinHTTP 错误码 " + std::to_string(err) + ")";
        return out;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
    out.httpStatus = static_cast<int>(statusCode);
    out.transportOk = true;

    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
        std::string chunk(avail, '\0');
        DWORD read = 0;
        if (WinHttpReadData(hRequest, chunk.data(), avail, &read) && read > 0) {
            chunk.resize(read);
            out.body += chunk;
        } else {
            break;
        }
    }

    WinHttpCloseHandle(hRequest);
    return out;
}

AIResponse DeepSeekClient::askSync(const std::string& systemPrompt,
                                   const std::string& userPrompt,
                                   int maxTokens) const {
    return askWithToolsSync(systemPrompt, userPrompt, {}, nullptr, 1, maxTokens);
}

AIResponse DeepSeekClient::askWithToolsSync(const std::string& systemPrompt,
                                            const std::string& userPrompt,
                                            const std::vector<AIToolDef>& tools,
                                            const AIToolExecutor& executor,
                                            int maxRounds,
                                            int maxTokens) const {
    AIResponse finalResp;
    AIConfig cfg = config();
    if (cfg.apiKey.empty()) {
        finalResp.errorMessage = "尚未配置 DeepSeek API Key。请点击「API设置」输入密钥。";
        return finalResp;
    }

    std::string activeModel = cfg.model;
    bool allowThinking = true;
    std::string toolsJson = buildToolsJson(tools);

    // Maintain conversation messages as JSON array entries
    std::vector<std::string> msgEntries;
    msgEntries.push_back("{\"role\":\"system\",\"content\":\"" + json::escape(systemPrompt) + "\"}");
    msgEntries.push_back("{\"role\":\"user\",\"content\":\"" + json::escape(userPrompt) + "\"}");

    auto joinMessages = [&]() {
        std::ostringstream oss;
        oss << "[";
        for (size_t i = 0; i < msgEntries.size(); ++i) {
            if (i > 0) oss << ",";
            oss << msgEntries[i];
        }
        oss << "]";
        return oss.str();
    };

    for (int round = 0; round < std::max(1, maxRounds); ++round) {
        std::string msgsJson = joinMessages();
        auto raw = postChatCompletions(cfg, activeModel, msgsJson, toolsJson, maxTokens, allowThinking);

        // Compatibility fallback 1: official api.deepseek.com uses "deepseek-flash" for DeepSeek-V4.1-Flash-1017
        if (raw.transportOk && raw.httpStatus == 400 &&
            activeModel == "deepseek-flash-1017" &&
            cfg.baseUrl.find("deepseek.com") != std::string::npos) {
            activeModel = "deepseek-flash";
            raw = postChatCompletions(cfg, activeModel, msgsJson, toolsJson, maxTokens, allowThinking);
        }
        // Compatibility fallback 2: relay doesn't recognize "thinking" parameter
        if (raw.transportOk && raw.httpStatus == 400 && allowThinking &&
            raw.body.find("thinking") != std::string::npos) {
            allowThinking = false;
            raw = postChatCompletions(cfg, activeModel, msgsJson, toolsJson, maxTokens, false);
        }
        // Compatibility fallback 3: relay doesn't support "tools" parameter
        if (raw.transportOk && raw.httpStatus == 400 && !toolsJson.empty() &&
            (raw.body.find("tool") != std::string::npos || raw.body.find("function") != std::string::npos)) {
            toolsJson.clear();
            raw = postChatCompletions(cfg, activeModel, msgsJson, "", maxTokens, allowThinking);
        }

        finalResp.httpStatus = raw.httpStatus;
        finalResp.effectiveModel = raw.effectiveModel;

        if (!raw.transportOk) {
            finalResp.errorMessage = raw.errorMessage;
            return finalResp;
        }

        auto parsed = json::parse(raw.body);
        if (raw.httpStatus < 200 || raw.httpStatus >= 300) {
            std::string msg = "API 返回 HTTP " + std::to_string(raw.httpStatus);
            if (parsed) {
                if (auto* errObj = parsed->get("error")) {
                    if (auto* em = errObj->get("message"); em && em->isString()) msg += ": " + em->asString();
                }
            }
            finalResp.errorMessage = msg;
            return finalResp;
        }

        if (!parsed) {
            finalResp.errorMessage = "无法解析 API 返回的 JSON 数据。";
            return finalResp;
        }

        const auto* choices = parsed->get("choices");
        if (!choices || !choices->isArray() || choices->asArray().empty()) {
            finalResp.errorMessage = "API 返回了空的 choices。";
            return finalResp;
        }

        const auto* msg = choices->asArray()[0].get("message");
        if (!msg || !msg->isObject()) {
            finalResp.errorMessage = "API 响应缺少 message 字段。";
            return finalResp;
        }

        std::string content = msg->get("content") && msg->get("content")->isString()
                                  ? msg->get("content")->asString()
                                  : "";
        if (auto* rc = msg->get("reasoning_content"); rc && rc->isString()) {
            finalResp.reasoning = rc->asString();
        }

        const auto* toolCalls = msg->get("tool_calls");
        if (toolCalls && toolCalls->isArray() && !toolCalls->asArray().empty() && executor) {
            // Re-serialize assistant message with tool_calls for the next turn
            std::ostringstream asst;
            asst << "{\"role\":\"assistant\",\"content\":";
            if (content.empty()) asst << "null";
            else asst << "\"" << json::escape(content) << "\"";
            asst << ",\"tool_calls\":[";

            std::vector<std::string> toolResultMsgs;
            bool committed = false;

            const auto& arr = toolCalls->asArray();
            for (size_t i = 0; i < arr.size(); ++i) {
                const auto& tc = arr[i];
                std::string tcId = tc.get("id") ? tc.get("id")->asString() : ("call_" + std::to_string(i));
                const auto* fn = tc.get("function");
                std::string fnName = (fn && fn->get("name")) ? fn->get("name")->asString() : "";
                std::string fnArgs = (fn && fn->get("arguments")) ? fn->get("arguments")->asString() : "{}";

                if (i > 0) asst << ",";
                asst << "{\"id\":\"" << json::escape(tcId) << "\",\"type\":\"function\",\"function\":{"
                     << "\"name\":\"" << json::escape(fnName) << "\","
                     << "\"arguments\":\"" << json::escape(fnArgs) << "\"}}";

                // Execute local C++20 engine tool!
                std::string toolOut = executor(fnName, fnArgs);
                finalResp.toolTraces.push_back({ fnName, "" });

                // If DeepSeek called commit_move, extract move_id & human explanation immediately!
                if (fnName == "commit_move") {
                    if (auto argsVal = json::parse(fnArgs)) {
                        if (auto* mid = argsVal->get("move_id"); mid && mid->isNumber()) {
                            finalResp.committedMoveId = static_cast<int>(std::get<double>(mid->data));
                        }
                        if (auto* exp = argsVal->get("explanation"); exp && exp->isString() && !exp->asString().empty()) {
                            finalResp.content = stripProtocolLines(exp->asString());
                            committed = true;
                        }
                    }
                    if (auto resVal = json::parse(toolOut)) {
                        if (auto* code = resVal->get("action_code"); code && code->isString()) {
                            finalResp.actionCode = code->asString();
                        }
                    }
                }

                toolResultMsgs.push_back(
                    "{\"role\":\"tool\",\"tool_call_id\":\"" + json::escape(tcId) +
                    "\",\"content\":\"" + json::escape(toolOut) + "\"}");
            }
            asst << "]}";
            msgEntries.push_back(asst.str());
            for (auto& tm : toolResultMsgs) msgEntries.push_back(std::move(tm));

            // If commit_move already succeeded with a valid move_id + explanation, finish cleanly without wasting an extra RTT!
            if (committed && finalResp.committedMoveId >= 0 && !finalResp.actionCode.empty()) {
                finalResp.ok = true;
                return finalResp;
            }
            continue;
        }

        // Regular assistant final text reply
        if (!content.empty()) {
            if (finalResp.committedMoveId < 0) {
                finalResp.committedMoveId = extractMoveId(content);
            }
            if (finalResp.actionCode.empty()) {
                finalResp.actionCode = extractActionCode(content);
            }
            std::string cleaned = stripProtocolLines(content);
            if (!cleaned.empty()) finalResp.content = cleaned;
            finalResp.ok = true;
            return finalResp;
        }
    }

    if (!finalResp.content.empty() || !finalResp.actionCode.empty()) {
        finalResp.ok = true;
        return finalResp;
    }
    finalResp.errorMessage = "DeepSeek 多轮工具调用未返回最终结论。";
    return finalResp;
}

} // namespace w7
