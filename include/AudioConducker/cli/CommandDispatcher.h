#pragma once

#include "AudioConducker/cli/CommandParser.h"
#include "AudioConducker/core/AudioMonitor.h"
#include "AudioConducker/core/ConfigManager.h"
#include "AudioConducker/core/DuckingEngine.h"

namespace AudioConducker {

class MockAudioBackend;

struct CommandResult {
    bool success;
    std::string message;
};

class CommandDispatcher {
public:
    CommandDispatcher(IAudioBackend& backend, AudioMonitor& monitor, DuckingEngine& engine,
                      ConfigManager& config, bool duckingEnabled, MockAudioBackend* demo = nullptr);

    CommandResult execute(const Command& command);
    void tick(float deltaTime, bool watchNodes);

private:
    IAudioBackend& backend_;
    AudioMonitor& monitor_;
    DuckingEngine& engine_;
    ConfigManager& config_;
    bool duckingEnabled_;
    MockAudioBackend* demo_;
    std::optional<StreamId> focusId_;
};

} // namespace AudioConducker
