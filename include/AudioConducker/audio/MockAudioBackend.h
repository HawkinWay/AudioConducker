#pragma once

#include "AudioConducker/audio/IAudioBackend.h"

namespace AudioConducker {

class MockAudioBackend final : public IAudioBackend {
public:
    std::vector<AudioStream> getStreams() override;
    void setVolume(StreamId id, float volume) override;
    void setActive(StreamId id, bool active);

private:
    std::vector<AudioStream> streams_{
        {1, "demo-firefox", "Firefox", "Stream/Output/Audio", "Demo playback", 0.8f},
        {2, "demo-vlc", "VLC", "Stream/Output/Audio", "Demo playback", 0.6f},
        {3, "demo-music", "Music Player", "Stream/Output/Audio", "Demo playback", 1.f}
    };
};

} // namespace AudioConducker
