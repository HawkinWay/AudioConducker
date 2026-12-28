#pragma once

#include "AudioConducker/core/ConfigManager.h"
#include <string>

namespace AudioConducker{

class CLI{
public:
    enum class Mode { Legacy, Interactive, Voice, VoiceFile };

    CLI(int argc, char* argv[]);

    bool parse(ConfigManager& config);

    static void printHelp();
    static void printVersion();
    bool isShowNodes() const;
    bool isWatchingNodes() const;
    bool isDemo() const { return demo_; }
    Mode mode() const { return mode_; }
    const std::string& voiceFile() const { return voiceFile_; }

private:
    void selectMode(Mode mode);

    int argc_;
    char** argv_;

    bool isShowNodes_{false};
    bool isWatchNodes_{false};

    bool demo_{false};
    Mode mode_{Mode::Legacy};
    std::string voiceFile_;
};

} // namespace AudioConducker
