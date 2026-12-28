#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace AudioConducker {

enum class CommandType {
    List, GetVolume, SetVolume, SetFocus, EnableDucking, DisableDucking,
    Play, Stop, Help, Quit
};

struct Command {
    CommandType type;
    std::string application{};
    int percent{};
};

struct ParseResult {
    std::optional<Command> command;
    std::string error;
};

ParseResult parseCommand(std::string_view input);
std::string applicationKey(std::string_view input);
std::string describeCommand(const Command& command);

} // namespace AudioConducker
