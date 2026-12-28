#include "AudioConducker/cli/CLI.h"

#include <iostream>
#include <unordered_set>
#include <string>
#include <string_view>
#include <stdexcept>

namespace AudioConducker{

CLI::CLI(int argc, char* argv[]): argc_(argc), argv_(argv){}

void CLI::selectMode(Mode mode){
    if(mode_ != Mode::Legacy){
        throw std::runtime_error("Choose one of --interactive, --voice or --voice-file");
    }
    mode_ = mode;
}

bool CLI::parse(ConfigManager& config){

    for(int i = 1; i < argc_; i++){
        std::string arg = argv_[i];

        if(arg == "--help" || arg == "-H"){
            printHelp();
            return false;
        }
        else if(arg == "--version" || arg == "-v"){
            printVersion();
            return false;
        }
        else if(arg == "--nodes" || arg == "-n"){
            isShowNodes_ = true;
        }
        else if(arg == "--watch-nodes" || arg == "-w"){
            isWatchNodes_ = true;
        }
        else if(arg == "--demo"){
            demo_ = true;
        }
        else if(arg == "--interactive"){
            selectMode(Mode::Interactive);
        }
        else if(arg == "--voice"){
            selectMode(Mode::Voice);
        }
        else if(arg == "--voice-file"){
            selectMode(Mode::VoiceFile);
            if(i + 1 >= argc_ || std::string_view(argv_[i + 1]).empty() ||
               std::string_view(argv_[i + 1]).starts_with("--")){
                throw std::runtime_error("--voice-file requires a WAV path");
            }
            voiceFile_ = argv_[++i];
        }
        else if(arg == "--focus" || arg == "-f"){
            if(i + 1 >= argc_){
                throw std::runtime_error("-f(--focus) <app> requires an application name");
            }
            
            config.setFocusApplication(argv_[++i]);
        }
        else if(arg == "--duck" || arg == "-d"){
            if(i + 1 >= argc_){
                throw std::runtime_error("-d(--duck) requires a percentage");
            }
            
            const int percentage = std::stoi(argv_[++i]);   // soit: string to integer
            
            if(percentage < 0 || percentage > 100){
                throw std::runtime_error("-d(--duck) <percent> must be between 0 and 100");
            }
            
            float amount = static_cast<float>(percentage) / 100.f;
            
            config.setDuckAmount(amount);
        }
        else if(arg == "--attack" || arg == "-a"){
            if(i + 1 >= argc_){
                throw std::runtime_error("-a(--attack) requires a milliseconds");
            }

            const float ms = std::stof(argv_[++i]);

            if(ms < 0){
                throw std::runtime_error("-a(--attack) <ms> must be between 0 and 500");
            }

            float attackTime = ms / 1000.f;

            config.setAttackTime(attackTime);
        }
        else if(arg == "--release" || arg == "-r"){
            if(i + 1 >= argc_){
                throw std::runtime_error("-r(--release) requires a milliseconds");
            }

            const float ms = std::stof(argv_[++i]);

            if(ms < 0){
                throw std::runtime_error("-r(--release) <ms> must be between 0 and 3000");
            }

            float releaseTime = ms / 1000.f;

            config.setReleaseTime(releaseTime);
        }
        else if(arg == "--hold" || arg == "-h"){
            if(i + 1 >= argc_){
                throw std::runtime_error("-h(--hold) requires a milliseconds");
            }

            const float ms = std::stof(argv_[++i]);

            if(ms < 0){
                throw std::runtime_error("-h(--hold) <ms> must be between 0 and 2000");
            }

            float holdTime = ms / 1000.f;

            config.setHoldTime(holdTime);
        }
        else if(arg == "--log" || arg == "-l"){
            if(i + 1 >= argc_){
                throw std::runtime_error("-l(--log) requires a log level: trace/debug/info/warn/error");
            }

            static const std::unordered_set<std::string> logSet = {"trace", "debug", "info", "warn", "error"};  // use static to initialize once

            std::string logLevel = argv_[++i];
            if(logSet.find(logLevel) != logSet.end()){
                config.setLogLevel(logLevel);
            }else{
                throw std::runtime_error("-l(--log) <level> must be: trace/debug/info/warn/error");
            }
            
        }
        else{
            throw std::runtime_error("AudioConducker: Unknown argument: " + arg + " \nUse -H or --help to find help");
        }
    }

    if(demo_ && mode_ == Mode::Legacy){
        mode_ = Mode::Interactive;
    }
    return true;
}

void CLI::printHelp(){
    std::cout
        << "\nAudioConducker - Dynamic audio ducking\n\n"
        << "Usage:\n"
        << "  audioconducker --focus <app> [--duck <percent>]\n\n"
        << "Options:\n"
        << "  -H, --help              Show this help message\n"
        << "  -v, --version           Show version\n\n"

        << "  -f, --focus <app>       Focus application\n"
        << "  -d, --duck <percent>    Duck amount (0-100, default: 50)\n"
        << "  -a, --attack <ms>       Attack time (0-500ms, default: 80)\n"
        << "  -r, --release <ms>      Release amount (0-3000ms, default: 500)\n"
        << "  -h, --hold <ms>         Hold amount (0-2000ms, default: 400)\n\n"

        << "  -l, --log <level>       Set log level: trace/debug/info/warn/error\n"
        << "  -n, --nodes             Show all valid nodes\n"
        << "  -w, --watch-nodes       Watch for nodes change\n\n"
        << "  --interactive           Read Chinese or English text commands\n"
        << "  --voice                 Record five seconds on Enter; run local Whisper\n"
        << "  --voice-file <wav>      Recognize one local WAV file (up to 30 seconds)\n"
        << "  --demo                  Use simulated audio streams (defaults to text mode)\n\n"
        << "Example:\n"
        << "  audioconducker --focus Firefox --duck 80\n"
        << "  audioconducker -f Firefox -d 60 -a 60 -r 500 -h 300\n"
        << "  audioconducker -n\n"
        << "  audioconducker --watch-nodes\n";
}

void CLI::printVersion(){
    std::cout << "AudioConducker v0.1.0\n";
}

bool CLI::isShowNodes() const{
    return isShowNodes_;
}

bool CLI::isWatchingNodes() const{
    return isWatchNodes_;
}

} // namespace AudioConducker
