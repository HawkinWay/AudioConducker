#include "AudioConducker/audio/MockAudioBackend.h"
#include "AudioConducker/cli/CLI.h"
#include "AudioConducker/cli/CommandDispatcher.h"
#include "AudioConducker/cli/SpeechRecognizer.h"

#if AUDIOCONDUCKER_HAS_PIPEWIRE
#include "AudioConducker/platform/pipewire/PipeWireBackend.h"
#endif

#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

#include <poll.h>
#include <unistd.h>

namespace {

using namespace AudioConducker;
using namespace std::chrono_literals;

static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> interrupted{false};

void signalHandler(int) {
    interrupted.store(true, std::memory_order_relaxed);
}

class TerminalInput {
public:
    std::optional<std::string> readLine(const std::function<void()>& tick) {
        while (!interrupted) {
            tick();
            const auto newline = pending_.find('\n');
            if (newline != std::string::npos) {
                auto line = pending_.substr(0, newline);
                pending_.erase(0, newline + 1);
                if (line.ends_with('\r')) line.pop_back();
                return line;
            }
            if (eof_) {
                if (pending_.empty()) return std::nullopt;
                return std::exchange(pending_, {});
            }

            pollfd fd{STDIN_FILENO, POLLIN, 0};
            const auto ready = poll(&fd, 1, 20);
            if (!ready || (ready < 0 && errno == EINTR)) continue;
            if (ready < 0) throw std::system_error(errno, std::generic_category(), "Waiting for terminal input");

            char bytes[1024];
            const auto count = read(STDIN_FILENO, bytes, sizeof(bytes));
            if (count < 0 && errno == EINTR) continue;
            if (count < 0) throw std::system_error(errno, std::generic_category(), "Reading terminal input");
            if (count == 0) eof_ = true;
            pending_.append(bytes, static_cast<std::size_t>(count));
            if (pending_.find('\n') == std::string::npos && pending_.size() > 4096) {
                throw std::runtime_error("Terminal input exceeds 4096 bytes without a newline.");
            }
        }
        return std::nullopt;
    }

private:
    std::string pending_;
    bool eof_ = false;
};

bool needsVoiceConfirmation(CommandType type) {
    using enum CommandType;
    return type != List && type != GetVolume && type != Help;
}

int runSession(const CLI& cli, ConfigManager& config, IAudioBackend& backend, MockAudioBackend* demo = nullptr) {
    AudioMonitor monitor(backend);
    DuckingEngine engine(backend, config.getDuckAmount(), config.getAttackTime(), config.getReleaseTime(),
                        config.getHoldTime());
    const auto mode = cli.mode();
    CommandDispatcher dispatcher(backend, monitor, engine, config, mode == CLI::Mode::Legacy, demo);
    const std::string prefix = demo ? "[DEMO] " : "";
    std::cout << '\n' << prefix << "AudioConducker initialized"
              << (demo ? " (simulated streams)" : "") << ".\n";
    if (cli.isShowNodes()) monitor.showNodes();

    auto lastTick = Clock::now() - 20ms;
    const auto tick = [&] {
        const auto now = Clock::now();
        if (now - lastTick < 20ms) return;
        dispatcher.tick(std::chrono::duration<float>(now - lastTick).count(), cli.isWatchingNodes());
        lastTick = now;
    };
    const auto waitForTick = [&] {
        tick();
        if (interrupted) return false;
        std::this_thread::sleep_until(lastTick + 20ms);
        return !interrupted;
    };

    TerminalInput input;
    // Return both the status for --voice-file and whether the session should exit.
    const auto handle = [&](const std::string& text, bool fromVoice) -> std::pair<int, bool> {
        if (interrupted) return {1, true};
        if (fromVoice) std::cout << prefix << "Recognized / 识别结果: " << text << '\n';
        const auto parsed = parseCommand(text);
        if (!parsed.command) {
            std::cout << prefix << "Error: " << parsed.error << '\n';
            return {1, false};
        }

        const auto& command = *parsed.command;
        if (fromVoice) {
            std::cout << prefix << "Parsed / 解析结果: " << describeCommand(command) << '\n';
            if (needsVoiceConfirmation(command.type)) {
                std::cout << prefix << "Apply this command? 输入 y 执行，其他输入取消 [y/N] " << std::flush;
                const auto answer = input.readLine(tick);
                if (interrupted || !answer || (*answer != "y" && *answer != "Y")) {
                    std::cout << prefix << "Cancelled. / 已取消。\n";
                    return {1, false};
                }
            }
        }

        const auto result = dispatcher.execute(command);
        std::cout << prefix << (result.success ? "OK: " : "Error: ") << result.message << '\n';
        return {result.success ? 0 : 1, command.type == CommandType::Quit};
    };

    const auto run = [&] {
        if (mode == CLI::Mode::Legacy) {
            std::cout << "\n*Focus application: " << config.getFocusApplication()
                      << "\n*Duck amount: " << config.getDuckAmount() * 100.f << "%"
                      << "\n-attack: " << config.getAttackTime() * 1000.f << "ms"
                      << "\n-release: " << config.getReleaseTime() * 1000.f << "ms"
                      << "\n-hold: " << config.getHoldTime() * 1000.f << "ms"
                      << "\n\nAudioConducker is running. Press Ctrl+C to stop.\n";
            while (waitForTick()) {}
            return 0;
        }

        if (mode == CLI::Mode::Interactive) {
            std::cout << prefix << "Type help for examples. 输入 help 查看示例。Ctrl+C or quit to exit.\n";
            while (!interrupted) {
                std::cout << prefix << "> " << std::flush;
                const auto line = input.readLine(tick);
                if (!line) break;
                if (!line->empty() && handle(*line, false).second) break;
            }
            return 0;
        }

        SpeechRecognizer recognizer(waitForTick);
        if (mode == CLI::Mode::VoiceFile) {
            std::cout << prefix << "Recognizing local WAV ...\n" << std::flush;
            const auto transcript = recognizer.recognize(cli.voiceFile());
            return handle(transcript, true).first;
        }

        while (!interrupted) {
            std::cout << prefix << "Enter to record for 5 seconds, or type quit. / 回车录音，输入 quit 退出。 "
                      << std::flush;
            const auto line = input.readLine(tick);
            if (!line || *line == "quit" || *line == "退出") break;
            if (*line == "help") {
                std::cout << dispatcher.execute({CommandType::Help}).message << '\n';
                continue;
            }
            if (!line->empty()) continue;

            std::cout << prefix << "Recording ... / 正在录音。\n" << std::flush;
            std::string transcript;
            try {
                transcript = recognizer.recognize("");
            } catch (const std::exception& error) {
                if (!interrupted) std::cerr << prefix << "Speech error: " << error.what() << '\n';
                continue;
            }
            if (handle(transcript, true).second) break;
        }
        return 0;
    };

    int result{};
    try {
        result = run();
    } catch (...) {
        engine.shutDown();
        throw;
    }
    engine.shutDown();
    std::cout << prefix << "Program stopped.\n";
    return result;
}

#if AUDIOCONDUCKER_HAS_PIPEWIRE
int runPipeWire(const CLI& cli, ConfigManager& config) {
    PipeWireContext context;
    PipeWireBackend backend(context);
    backend.initialize();

    std::thread loop([&] { pw_main_loop_run(context.getMainLoop()); });
    int result{};
    try {
        context.sync();
        result = runSession(cli, config, backend);
        context.sync();
        backend.shutdown();
    } catch (...) {
        context.quit();
        loop.join();
        throw;
    }
    context.quit();
    loop.join();
    return result;
}
#endif

} // namespace

int main(int argc, char* argv[]) {
    try {
        ConfigManager config;
        CLI cli(argc, argv);
        if (!cli.parse(config)) return 0;
        spdlog::set_level(spdlog::level::from_str(config.getLogLevel()));
        std::signal(SIGINT, signalHandler);
        std::signal(SIGTERM, signalHandler);

        if (cli.isDemo()) {
            MockAudioBackend backend;
            return runSession(cli, config, backend, &backend);
        }
#if AUDIOCONDUCKER_HAS_PIPEWIRE
        return runPipeWire(cli, config);
#else
        throw std::runtime_error("This build has no PipeWire backend. Start with --demo.");
#endif
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
