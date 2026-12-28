#pragma once

#include <functional>
#include <string>

namespace AudioConducker {

class SpeechRecognizer {
public:
    // waitForTick runs the audio control loop and returns false when interrupted.
    explicit SpeechRecognizer(std::function<bool()> waitForTick);

    // An empty path records from the default microphone.
    std::string recognize(const std::string& wavPath) const;

private:
    std::function<bool()> waitForTick_;
    std::string whisper_;
    std::string model_;
    std::string language_;
};

} // namespace AudioConducker
