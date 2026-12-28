#include "AudioConducker/cli/SpeechRecognizer.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace AudioConducker {
namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

constexpr int sampleRate = 16000;
constexpr int maxSeconds = 30;

std::string setting(const char* name, const char* fallback) {
    const auto* value = std::getenv(name);
    return value && *value ? value : fallback;
}

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        auto path = (fs::temp_directory_path() / "audioconducker-XXXXXX").string();
        if (!mkdtemp(path.data())) {
            throw std::system_error(errno, std::generic_category(), "Unable to create a speech working directory");
        }
        path_ = path;
    }

    ~TemporaryDirectory() {
        std::error_code error;
        fs::remove_all(path_, error);
    }

    const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

void terminateChild(pid_t pid) {
    kill(pid, SIGKILL);
    while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
}

void runChild(std::vector<std::string> args, std::chrono::seconds timeout,
              const std::function<bool()>& waitForTick, const char* operation) {
    if (!waitForTick()) throw std::runtime_error("Speech operation interrupted.");

    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    int error = posix_spawn_file_actions_init(&actions);
    if (error) throw std::system_error(error, std::generic_category(), operation);
    error = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    if (!error) {
        error = posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    }
    pid_t pid{};
    if (!error) error = posix_spawnp(&pid, argv.front(), &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error) throw std::system_error(error, std::generic_category(), operation);

    const auto deadline = std::chrono::steady_clock::now() + timeout;
    try {
        for (;;) {
            int status{};
            const auto result = waitpid(pid, &status, WNOHANG);
            if (result == pid) {
                pid = 0;
                if (WIFEXITED(status) && WEXITSTATUS(status) == 0) return;
                throw std::runtime_error(std::string(operation) + " failed. Check the tool, input and model.");
            }
            if (result < 0 && errno != EINTR) {
                const int waitError = errno;
                if (waitError == ECHILD) pid = 0;
                throw std::system_error(waitError, std::generic_category(), operation);
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                throw std::runtime_error(std::string(operation) + " timed out.");
            }
            if (!waitForTick()) throw std::runtime_error("Speech operation interrupted.");
        }
    } catch (...) {
        if (pid) terminateChild(pid);
        throw;
    }
}

// FFmpeg writes mono 16 kHz signed 16-bit PCM. Inspect the RIFF data chunk before
// running Whisper, which can produce plausible text even for silent clips.
void checkRecording(const fs::path& path) {
    std::ifstream wav(path, std::ios::binary);
    std::array<unsigned char, 12> header{};
    wav.read(reinterpret_cast<char*>(header.data()), header.size());
    if (!wav || std::string_view(reinterpret_cast<const char*>(header.data()), 4) != "RIFF" ||
        std::string_view(reinterpret_cast<const char*>(header.data() + 8), 4) != "WAVE") {
        throw std::runtime_error("Unable to read the normalized WAV.");
    }

    std::array<unsigned char, 8> chunk{};
    while (wav.read(reinterpret_cast<char*>(chunk.data()), chunk.size())) {
        std::uint32_t size = 0;
        for (int i = 0; i < 4; ++i) size |= std::uint32_t(chunk[4 + i]) << (8 * i);
        if (std::string_view(reinterpret_cast<const char*>(chunk.data()), 4) != "data") {
            wav.seekg(static_cast<std::streamoff>(size) + (size % 2), std::ios::cur);
            continue;
        }
        if (size > sampleRate * maxSeconds * 2) {
            throw std::runtime_error("WAV exceeds 30 seconds. Use a short recording with one command.");
        }
        if (size % 2 != 0) throw std::runtime_error("Invalid PCM data size.");
        std::vector<unsigned char> samples(size);
        if (size == 0 || !wav.read(reinterpret_cast<char*>(samples.data()), size)) break;

        // Test 100 ms windows so silence before/after a short utterance does not mask it.
        constexpr std::size_t window = sampleRate / 10 * 2;
        constexpr double threshold = 0.002;
        for (std::size_t start = 0; start < samples.size(); start += window) {
            const auto end = std::min(start + window, samples.size());
            double squares = 0;
            for (auto i = start; i < end; i += 2) {
                const int value = samples[i] | (samples[i + 1] << 8);
                const double sample = (value >= 32768 ? value - 65536 : value) / 32768.0;
                squares += sample * sample;
            }
            if (squares > threshold * threshold * ((end - start) / 2)) return;
        }
        throw std::runtime_error("The audio is silent or too quiet. No command was run.");
    }
    throw std::runtime_error("No audio samples in the normalized WAV.");
}

std::string readTranscript(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::string text;
    char ch{};
    while (input.get(ch)) {
        if (text.size() >= 512) throw std::runtime_error("Transcript too long for one command.");
        if (ch == '\r' || ch == '\n' || ch == '\t') ch = ' ';
        if (static_cast<unsigned char>(ch) < 32 || ch == 127) {
            throw std::runtime_error("Invalid character in the transcript.");
        }
        text += ch;
    }
    const auto first = text.find_first_not_of(' ');
    if (!input.eof() || first == std::string::npos) {
        throw std::runtime_error("Whisper did not produce a usable transcript.");
    }
    return text.substr(first, text.find_last_not_of(' ') - first + 1);
}

} // namespace

SpeechRecognizer::SpeechRecognizer(std::function<bool()> waitForTick)
    : waitForTick_(std::move(waitForTick)),
      whisper_(setting("AUDIOCONDUCKER_WHISPER", "whisper-cli")),
      model_(setting("AUDIOCONDUCKER_WHISPER_MODEL", "models/ggml-tiny.bin")),
      language_(setting("AUDIOCONDUCKER_WHISPER_LANG", "auto")) {
    if (language_ != "auto" && language_ != "zh" && language_ != "en") {
        throw std::runtime_error("AUDIOCONDUCKER_WHISPER_LANG must be auto, zh or en.");
    }
    if (!fs::is_regular_file(model_) || fs::file_size(model_) == 0) {
        throw std::runtime_error("Whisper model not found or empty: " + model_
                                 + ". Set AUDIOCONDUCKER_WHISPER_MODEL to a local multilingual model.");
    }
    model_ = fs::absolute(model_).string();
}

std::string SpeechRecognizer::recognize(const std::string& wavPath) const {
    TemporaryDirectory tmp;
    const auto wav = (tmp.path() / "speech.wav").string();
    const auto transcript = (tmp.path() / "transcript").string();
    std::vector<std::string> ffmpeg{"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-xerror"};
    if (wavPath.empty()) {
#ifdef __APPLE__
        ffmpeg.insert(ffmpeg.end(), {"-f", "avfoundation", "-i", setting("AUDIOCONDUCKER_MIC", ":0")});
#else
        ffmpeg.insert(ffmpeg.end(), {"-f", "pulse", "-i", setting("AUDIOCONDUCKER_MIC", "default")});
#endif
    } else {
        const auto source = fs::absolute(wavPath);
        auto extension = source.extension().string();
        std::ranges::transform(extension, extension.begin(),
                              [](char ch) { return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch; });
        if (extension != ".wav" || !fs::is_regular_file(source)) {
            throw std::runtime_error("--voice-file requires an existing local WAV file: " + wavPath);
        }
        ffmpeg.insert(ffmpeg.end(), {"-protocol_whitelist", "file", "-f", "wav", "-i", source.string()});
    }
    ffmpeg.insert(ffmpeg.end(), {"-t", wavPath.empty() ? "5" : "31", "-map", "0:a:0",
                                 "-ac", "1", "-ar", "16000", "-c:a", "pcm_s16le", wav});
    runChild(std::move(ffmpeg), 20s, waitForTick_, wavPath.empty() ? "Microphone recording" : "WAV conversion");
    checkRecording(wav);
    runChild({whisper_, "-m", model_, "-f", wav, "-l", language_, "-otxt", "-of", transcript,
              "-np", "-ng", "-t", "4", "-nf", "-sns"}, 90s, waitForTick_, "Whisper recognition");
    return readTranscript(transcript + ".txt");
}

} // namespace AudioConducker
