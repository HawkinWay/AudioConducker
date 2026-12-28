#include "AudioConducker/cli/CommandDispatcher.h"

#include "AudioConducker/audio/MockAudioBackend.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace AudioConducker {
namespace {

std::string label(const AudioStream& stream) {
    const auto& name = stream.application.empty() ? stream.name : stream.application;
    return name + " (#" + std::to_string(stream.id) + ")";
}

std::string status(const AudioStream& stream) {
    return label(stream) + "  " + std::to_string(std::lround(stream.volume * 100.f)) + "%  "
           + (stream.isActive ? "active" : "inactive")
           + (stream.controllable ? "" : "  (read-only)");
}

std::vector<AudioStream> matchStreams(const std::vector<AudioStream>& streams, const std::string& target) {
    if (target.empty()) return {};
    const auto key = applicationKey(target);
    std::vector<AudioStream> exact;
    std::vector<AudioStream> partial;
    for (const auto& stream : streams) {
        const auto app = applicationKey(stream.application.empty() ? stream.name : stream.application);
        if (key == app || key == "#" + std::to_string(stream.id)) {
            exact.push_back(stream);
        } else if (!key.starts_with('#') && app.find(key) != std::string::npos) {
            partial.push_back(stream);
        }
    }
    return exact.empty() ? partial : exact;
}

constexpr auto helpText =
    "列出当前的音频应用 / list audio apps\n"
    "查询 Firefox 的音量 / get volume of Firefox\n"
    "把 Firefox 的音量调到百分之三十 / set volume of Firefox to 30%\n"
    "把 VLC 设为焦点应用 / focus VLC\n"
    "开启自动闪避 / enable ducking\n"
    "关闭自动闪避 / disable ducking\n"
    "Use #ID to select one session, e.g. get volume of #1.\n"
    "退出 / quit";

} // namespace

CommandDispatcher::CommandDispatcher(IAudioBackend& backend, AudioMonitor& monitor, DuckingEngine& engine,
                                     ConfigManager& config, bool duckingEnabled, MockAudioBackend* demo)
    : backend_(backend), monitor_(monitor), engine_(engine), config_(config),
      duckingEnabled_(duckingEnabled), demo_(demo) {}

void CommandDispatcher::tick(float deltaTime, bool watchNodes) {
    monitor_.update();
    if (watchNodes) monitor_.watchNodes();
    if (!duckingEnabled_) return;

    const auto application = config_.getFocusApplication();
    std::optional<StreamId> focus;
    if (!focusId_) {
        focus = monitor_.findStreamByApplication(application);
    } else {
        for (const auto& stream : monitor_.getActiveStreams()) {
            const auto& name = stream.application.empty() ? stream.name : stream.application;
            if (stream.id == *focusId_ && name == application && stream.isActive && stream.controllable) {
                focus = stream.id;
                break;
            }
        }
    }
    engine_.process(focus, deltaTime);
}

CommandResult CommandDispatcher::execute(const Command& command) {
    using enum CommandType;
    switch (command.type) {
    case Help:
        return {true, std::string(helpText) + (demo_ ? "\n[DEMO] simulate VLC on / simulate VLC off" : "")};
    case Quit:
        return {true, "Exiting."};
    case EnableDucking:
        duckingEnabled_ = true;
        return {true, "Automatic ducking enabled for " + config_.getFocusApplication() +
                      (focusId_ ? " (#" + std::to_string(*focusId_) + ")." : ".")};
    case DisableDucking:
        duckingEnabled_ = false;
        engine_.shutDown();
        return {true, "Automatic ducking disabled. Saved volumes restored."};
    default:
        break;
    }

    if ((command.type == Play || command.type == Stop) && !demo_) {
        return {false, "Playback simulation requires --demo."};
    }
    if (command.type == SetVolume && (command.percent < 0 || command.percent > 100)) {
        return {false, "Volume must be an integer from 0 to 100%."};
    }

    monitor_.update();
    auto streams = monitor_.getActiveStreams();
    std::ranges::sort(streams, {}, &AudioStream::id);
    if (command.type == List) {
        if (streams.empty()) return {true, "No audio sessions found. Start playback and try again."};
        std::ostringstream result;
        result << "Audio applications";
        for (const auto& stream : streams) result << '\n' << status(stream);
        return {true, result.str()};
    }

    const auto matches = matchStreams(streams, command.application);
    if (matches.empty()) {
        return {false, "Application not found: " + command.application + ". Use list to see sessions."};
    }
    if (matches.size() > 1) {
        std::ostringstream result;
        result << "Ambiguous application. Choose a session by #ID:";
        for (const auto& stream : matches) result << '\n' << label(stream);
        return {false, result.str()};
    }

    const auto& stream = matches.front();
    if (command.type == GetVolume) return {true, status(stream)};
    if (!stream.controllable) return {false, "Session is read-only: " + label(stream)};

    switch (command.type) {
    case SetVolume: {
        const bool wasEnabled = duckingEnabled_;
        duckingEnabled_ = false;
        engine_.shutDown();
        backend_.setVolume(stream.id, command.percent / 100.f);
        return {true, label(stream) + " volume request: " + std::to_string(command.percent) + "%"
                      + (wasEnabled ? ". Automatic ducking disabled and saved volumes restored before setting." : ".")};
    }
    case SetFocus:
        engine_.shutDown();
        config_.setFocusApplication(stream.application.empty() ? stream.name : stream.application);
        focusId_ = stream.id;
        return {true, "Focus set to " + label(stream) + (duckingEnabled_ ? "." : ". Enable ducking to use it.")};
    case Play:
    case Stop: {
        const bool active = command.type == Play;
        demo_->setActive(stream.id, active);
        return {true, label(stream) + (active ? " simulated playback started." : " simulated playback stopped.")};
    }
    default:
        return {false, "Unsupported command."};
    }
}

} // namespace AudioConducker
