#include "AudioConducker/audio/MockAudioBackend.h"

#include <algorithm>

namespace AudioConducker {

std::vector<AudioStream> MockAudioBackend::getStreams() {
    return streams_;
}

void MockAudioBackend::setVolume(StreamId id, float volume) {
    auto stream = std::ranges::find(streams_, id, &AudioStream::id);
    if (stream != streams_.end()) {
        stream->volume = volume;
    }
}

void MockAudioBackend::setActive(StreamId id, bool active) {
    auto stream = std::ranges::find(streams_, id, &AudioStream::id);
    if (stream != streams_.end()) {
        stream->isActive = active;
    }
}

} // namespace AudioConducker
