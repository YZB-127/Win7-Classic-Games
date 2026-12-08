#include "games/game_base.hpp"
#include "common/json_util.hpp"
#include <sstream>

namespace w7 {

std::vector<AIToolDef> AIToolSession::toolDefinitions() {
    return {
        {
            "inspect_engine_code",
            "读取当前游戏的纯原生 C++20 底层规则、数据结构、合法走法判定逻辑与胜负条件，帮助你从引擎底层理解并制定最高胜率策略。",
            R"({"type":"object","properties":{},"required":[]})"
        },
        {
            "get_board_state",
            "获取当前牌局或雷区的完整精确 JSON 状态（包含每列暗牌数、明牌索引、收集堆、空当、余牌或扫雷坐标网格）。",
            R"({"type":"object","properties":{},"required":[]})"
        },
        {
            "list_all_legal_moves",
            "枚举当前引擎 100% 全部合法走法（包含蜘蛛拆顺子、空当超级连移、扫雷安全/雷格），每个走法都有唯一整数 move_id。",
            R"({"type":"object","properties":{},"required":[]})"
        },
        {
            "simulate_moves",
            "在 C++20 内存副本中试走一个或多个 move_id 动作，返回试走后的盘面评分、是否翻开暗牌、空列变化、后续合法步数等精确仿真结果。",
            R"({"type":"object","properties":{"move_ids":{"type":"array","items":{"type":"integer"},"description":"要依次在内存中模拟执行的 move_id 列表（1~4步）"}},"required":["move_ids"]})"
        },
        {
            "run_cpp_solver",
            "运行内置 C++20 高性能底层求解器（空当接龙 A* 搜索 / 纸牌与蜘蛛多步束搜索 / 扫雷精确 CSP 全排列概率求解器），返回经过数学搜索验证的高胜率最优 move_id 及推导依据。",
            R"({"type":"object","properties":{"max_nodes":{"type":"integer","description":"最大搜索节点数，建议 3000~12000"}},"required":[]})"
        },
        {
            "commit_move",
            "当你确定最终要推荐给玩家的唯一最优动作后调用此工具提交。move_id 必须是 list_all_legal_moves 中存在的合法编号；explanation 用自然易懂的中文向玩家解释（禁止包含原始协议代码或技术编号）。",
            R"({"type":"object","properties":{"move_id":{"type":"integer","description":"选中的合法走法 move_id"},"explanation":{"type":"string","description":"给人类玩家看的简明中文策略解释（40~120字，不要写 ACTION 或 move_id）"}},"required":["move_id","explanation"]})"
        }
    };
}

std::string AIToolSession::executeTool(const std::string& toolName, const std::string& argsJson) {
    if (toolName == "inspect_engine_code") {
        std::ostringstream oss;
        oss << "{\"engine_code_and_rules\":\"" << json::escape(getEngineCodeAndRulesUtf8()) << "\"}";
        return oss.str();
    }
    if (toolName == "get_board_state") {
        return getBoardStateJson();
    }
    if (toolName == "list_all_legal_moves") {
        std::ostringstream oss;
        oss << "{\"total_moves\":" << legalMoves_.size() << ",\"moves\":[";
        for (size_t i = 0; i < legalMoves_.size(); ++i) {
            if (i > 0) oss << ",";
            oss << "{\"move_id\":" << i
                << ",\"action_code\":\"" << json::escape(legalMoves_[i].actionCode) << "\""
                << ",\"desc\":\"" << json::escape(wideToUtf8(legalMoves_[i].summary)) << "\"}";
        }
        oss << "]}";
        return oss.str();
    }
    if (toolName == "simulate_moves") {
        std::vector<int> ids;
        if (auto v = json::parse(argsJson)) {
            if (auto* arr = v->get("move_ids"); arr && arr->isArray()) {
                for (const auto& item : arr->asArray()) {
                    if (item.isNumber()) ids.push_back(static_cast<int>(std::get<double>(item.data)));
                }
            }
        }
        return simulateMovesJson(ids);
    }
    if (toolName == "run_cpp_solver") {
        int maxNodes = 5000;
        if (auto v = json::parse(argsJson)) {
            if (auto* mn = v->get("max_nodes"); mn && mn->isNumber()) {
                maxNodes = std::clamp(static_cast<int>(std::get<double>(mn->data)), 500, 20000);
            }
        }
        return runDeepSolverJson(maxNodes);
    }
    if (toolName == "commit_move") {
        int mid = -1;
        if (auto v = json::parse(argsJson)) {
            if (auto* m = v->get("move_id"); m && m->isNumber()) {
                mid = static_cast<int>(std::get<double>(m->data));
            }
        }
        if (mid >= 0 && mid < static_cast<int>(legalMoves_.size())) {
            std::ostringstream oss;
            oss << "{\"ok\":true,\"move_id\":" << mid
                << ",\"action_code\":\"" << json::escape(legalMoves_[mid].actionCode) << "\""
                << ",\"human_desc\":\"" << json::escape(wideToUtf8(legalMoves_[mid].summary)) << "\"}";
            return oss.str();
        }
        return "{\"ok\":false,\"error\":\"Invalid move_id. Please pick a valid move_id from list_all_legal_moves.\"}";
    }
    return "{\"ok\":false,\"error\":\"Unknown tool\"}";
}

} // namespace w7
