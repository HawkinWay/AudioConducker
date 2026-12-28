#include "AudioConducker/cli/CommandParser.h"

#include <algorithm>
#include <charconv>
#include <regex>
#include <utility>

namespace AudioConducker {
namespace {

std::string trim(std::string_view input) {
    const auto first = input.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    return std::string(input.substr(first, input.find_last_not_of(" \t\r\n") - first + 1));
}

std::string normalize(std::string_view input) {
    std::string text = trim(input);
    // Whisper can emit traditional Chinese or alternate forms of an application name.
    constexpr std::pair<std::string_view, std::string_view> replacements[] = {
        {"當", "当"}, {"應", "应"}, {"個", "个"}, {"頻", "频"}, {"詢", "询"},
        {"顯", "显"}, {"調", "调"}, {"設", "设"}, {"為", "为"}, {"點", "点"},
        {"開", "开"}, {"啟", "启"}, {"關", "关"}, {"閉", "闭"}, {"自動", "自动"}, {"閃", "闪"},
        {"聲", "声"}, {"覽", "览"}, {"兩", "两"}, {"離", "离"}, {"幫", "帮"},
        {"％", "%"}, {"　", " "}, {"’", "'"}
    };
    for (auto [from, to] : replacements) {
        for (auto pos = text.find(from); pos != std::string::npos; pos = text.find(from, pos + to.size())) {
            text.replace(pos, from.size(), to);
        }
    }

    constexpr std::string_view punctuation[] = {"。", "！", "？", ".", "!", "?"};
    for (auto suffix : punctuation) {
        if (text.ends_with(suffix)) {
            text = trim(std::string_view(text).substr(0, text.size() - suffix.size()));
            break;
        }
    }
    return text;
}

std::optional<int> chineseDigit(std::string_view text) {
    constexpr std::string_view digits[] = {"零", "一", "二", "三", "四", "五", "六", "七", "八", "九"};
    if (text == "〇") return 0;
    if (text == "两") return 2;
    for (int i = 0; i < 10; ++i) {
        if (text == digits[i]) return i;
    }
    return std::nullopt;
}

std::optional<int> englishNumber(std::string text) {
    std::ranges::transform(text, text.begin(), [](char ch) {
        return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
    });
    if (text == "one hundred") return 100;
    constexpr std::string_view small[] = {
        "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine",
        "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"
    };
    for (int i = 0; i < 20; ++i) {
        if (text == small[i]) return i;
    }
    constexpr std::string_view tens[] = {"twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};
    const auto split = text.find_first_of(" -");
    const auto prefix = std::string_view(text).substr(0, split);
    for (int i = 0; i < 8; ++i) {
        if (prefix != tens[i]) continue;
        if (split == std::string::npos) return (i + 2) * 10;
        const auto suffix = trim(std::string_view(text).substr(split + 1));
        for (int j = 1; j < 10; ++j) {
            if (suffix == small[j]) return (i + 2) * 10 + j;
        }
    }
    return std::nullopt;
}

std::optional<int> volumePercent(std::string_view value) {
    std::string text = trim(value);
    if (text.starts_with("百分之")) text = trim(std::string_view(text).substr(std::string_view("百分之").size()));
    if (text.ends_with("%")) text = trim(std::string_view(text).substr(0, text.size() - 1));

    int percent{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), percent);
    if (error == std::errc{} && end == text.data() + text.size() && text.front() != '-') {
        if (percent <= 100) return percent;
        return std::nullopt;
    }
    if (auto digit = chineseDigit(text)) return digit;
    if (text == "一百") return 100;
    if (auto number = englishNumber(text)) return number;

    constexpr std::string_view ten = "十";
    const auto separator = text.find(ten);
    if (separator == std::string::npos) return std::nullopt;
    const std::string_view tens = std::string_view(text).substr(0, separator);
    const std::string_view units = std::string_view(text).substr(separator + ten.size());
    const auto high = tens.empty() ? std::optional{1} : chineseDigit(tens);
    const auto low = units.empty() ? std::optional{0} : chineseDigit(units);
    if (high && *high > 0 && low) return 10 * *high + *low;
    return std::nullopt;
}

} // namespace

std::string applicationKey(std::string_view input) {
    std::string name = normalize(input);
    for (char& ch : name) {
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    }
    if (name == "火狐" || name == "火狐浏览器") return "firefox";
    return name;
}

ParseResult parseCommand(std::string_view input) {
    if (input.size() > 512 || input.find_first_of("\r\n") != std::string_view::npos) {
        return {{}, "Enter one short command at a time. / 一次请输入一条简短指令。"};
    }
    const auto text = normalize(input);
    using enum CommandType;
    struct Pattern {
        CommandType type;
        std::regex expression;
    };
    static const Pattern patterns[] = {
        {List, std::regex(R"(^(?:list|list (?:the )?(?:audio )?(?:apps|applications|sessions|streams)|(?:列出|显示|查看)\s*(?:当前(?:的)?\s*)?(?:音频应用|音频会话|应用列表))$)", std::regex::icase)},
        {EnableDucking, std::regex(R"(^(?:(?:enable|turn on) (?:auto(?:matic)? )?ducking|(?:开启|打开|启用)\s*(?:自动)?闪避)$)", std::regex::icase)},
        {DisableDucking, std::regex(R"(^(?:(?:disable|turn off) (?:auto(?:matic)? )?ducking|(?:关闭|停止|禁用)\s*(?:自动)?闪避)$)", std::regex::icase)},
        {SetVolume, std::regex(R"(^set\s+(?:the\s+)?volume\s+(?:of\s+)?(.+?)\s+to\s+(.+?)(?:\s+percent)?$)", std::regex::icase)},
        {SetVolume, std::regex(R"(^set\s+(.+?)(?:'s)?\s+volume\s+to\s+(.+?)(?:\s+percent)?$)", std::regex::icase)},
        {SetVolume, std::regex(R"(^(?:把|将)?\s*(.+?)\s*(?:的)?\s*音量\s*(?:调到|设为|设置为|调至|调整到)\s*(.+)$)")},
        {GetVolume, std::regex(R"(^(?:(?:get|check|show)\s+(?:the\s+)?volume\s+(?:of\s+)?(.+)|(?:查询|查看)\s*(.+?)\s*(?:的)?\s*音量)$)", std::regex::icase)},
        {SetFocus, std::regex(R"(^(?:focus\s+(.+)|(?:把|将)?\s*(.+?)\s*(?:设为|设置为|设置成)\s*焦点(?:应用)?)$)", std::regex::icase)},
        {Play, std::regex(R"(^simulate\s+(.+?)\s+on$)", std::regex::icase)},
        {Stop, std::regex(R"(^simulate\s+(.+?)\s+off$)", std::regex::icase)},
        {Help, std::regex(R"(^(?:help|帮助)$)", std::regex::icase)},
        {Quit, std::regex(R"(^(?:quit|exit|退出|离开)$)", std::regex::icase)}
    };
    for (const auto& pattern : patterns) {
        std::smatch match;
        if (!std::regex_match(text, match, pattern.expression)) continue;
        Command command{pattern.type};
        if (command.type == SetVolume) {
            command.application = trim(match[1].str());
            const auto percent = volumePercent(match[2].str());
            if (!percent) return {{}, "Volume must be an integer from 0 to 100%. / 音量须为 0% 到 100% 的整数。"};
            command.percent = *percent;
        } else if (match.size() > 1) {
            command.application = trim(match[1].matched ? match[1].str() : match[2].str());
        }
        return {command, {}};
    }
    return {{}, "Command not recognized. Type help. / 无法识别指令，输入 help 查看示例。"};
}

std::string describeCommand(const Command& command) {
    using enum CommandType;
    switch (command.type) {
    case List: return "List audio applications";
    case GetVolume: return "Get volume of " + command.application;
    case SetVolume: return "Set volume of " + command.application + " to " + std::to_string(command.percent) + "%";
    case SetFocus: return "Set focus to " + command.application;
    case EnableDucking: return "Enable automatic ducking";
    case DisableDucking: return "Disable automatic ducking and restore volume";
    case Play: return "Simulate playback on " + command.application;
    case Stop: return "Simulate stopping " + command.application;
    case Help: return "Show command help";
    case Quit: return "Quit";
    }
    return {};
}

} // namespace AudioConducker
