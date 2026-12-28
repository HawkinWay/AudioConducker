#include <gtest/gtest.h>

#include "AudioConducker/audio/MockAudioBackend.h"
#include "AudioConducker/cli/CommandDispatcher.h"

using namespace AudioConducker;

TEST(CommandParser, ParsesChineseExamples) {
    const struct {
        const char* text;
        CommandType type;
        const char* application;
        int percent;
    } examples[] = {
        {"列出当前的音频应用", CommandType::List, "", 0},
        {"查询 Firefox 的音量", CommandType::GetVolume, "Firefox", 0},
        {"把 Firefox 的音量调到百分之三十", CommandType::SetVolume, "Firefox", 30},
        {"把 VLC 设为焦点应用", CommandType::SetFocus, "VLC", 0},
        {"开启自动闪避", CommandType::EnableDucking, "", 0},
        {"关闭自动闪避", CommandType::DisableDucking, "", 0},
        {"把火狐的音量調到百分之三十五。", CommandType::SetVolume, "火狐", 35},
        {"關閉自動閃避", CommandType::DisableDucking, "", 0}
    };
    for (const auto& example : examples) {
        SCOPED_TRACE(example.text);
        const auto result = parseCommand(example.text);
        ASSERT_TRUE(result.command) << result.error;
        EXPECT_EQ(result.command->type, example.type);
        EXPECT_EQ(result.command->application, example.application);
        EXPECT_EQ(result.command->percent, example.percent);
    }
}

TEST(CommandParser, ParsesEnglishNamesAndPercentages) {
    const auto list = parseCommand("  List audio applications.  ");
    ASSERT_TRUE(list.command);
    EXPECT_EQ(list.command->type, CommandType::List);

    const auto get = parseCommand("get volume of #3");
    ASSERT_TRUE(get.command);
    EXPECT_EQ(get.command->application, "#3");

    for (auto text : {"SET VOLUME OF Music Player TO 35%",
                      "Set volume of Music Player to 35 percent.",
                      "Set Music Player’s volume to 35 percent.",
                      "Set volume of Music Player to thirty-five percent."}) {
        const auto result = parseCommand(text);
        ASSERT_TRUE(result.command) << text << " " << result.error;
        EXPECT_EQ(result.command->type, CommandType::SetVolume);
        EXPECT_EQ(result.command->application, "Music Player");
        EXPECT_EQ(result.command->percent, 35);
    }
}

TEST(CommandParser, AllowsBothVolumeBoundaries) {
    const auto muted = parseCommand("set volume of VLC to 0%");
    ASSERT_TRUE(muted.command);
    EXPECT_EQ(muted.command->percent, 0);
    const auto full = parseCommand("把VLC音量设置为百分之一百");
    ASSERT_TRUE(full.command);
    EXPECT_EQ(full.command->percent, 100);
}

TEST(CommandParser, RejectsInvalidPercentages) {
    for (auto value : {"101%", "-1", "30.5", "10abc", "NaN", "百分之一百零一", "百分之", "99999999999"}) {
        const auto result = parseCommand(std::string("set volume of VLC to ") + value);
        EXPECT_FALSE(result.command) << value;
        EXPECT_NE(result.error.find("0 to 100%"), std::string::npos) << value;
    }
}

TEST(CommandParser, RejectsUnknownOrCombinedCommands) {
    for (auto text : {"hello", "do not enable ducking", "不开启自动闪避", "enable ducking; quit",
                      "list\nquit", "set volume of VLC to 20%; quit"}) {
        EXPECT_FALSE(parseCommand(text).command) << text;
    }
}

namespace {

class DemoSession : public ::testing::Test {
protected:
    MockAudioBackend backend;
    AudioMonitor monitor{backend};
    DuckingEngine engine{backend};
    ConfigManager config;
    CommandDispatcher dispatcher{backend, monitor, engine, config, false, &backend};

    CommandResult execute(const std::string& text) {
        const auto parsed = parseCommand(text);
        if (!parsed.command) return {false, parsed.error};
        return dispatcher.execute(*parsed.command);
    }

    void tick(int times) {
        for (int i = 0; i < times; ++i) dispatcher.tick(0.02f, false);
    }
};

} // namespace

TEST_F(DemoSession, ListsQueriesAndSetsVolumes) {
    EXPECT_NE(execute("list").message.find("Music Player (#3)  100%"), std::string::npos);
    EXPECT_NE(execute("查询火狐的音量").message.find("80%"), std::string::npos);
    EXPECT_TRUE(execute("把 Firefox 的音量调到百分之三十").success);
    EXPECT_NE(execute("get volume of #1").message.find("30%"), std::string::npos);
    EXPECT_FLOAT_EQ(backend.getStreams()[0].volume, 0.3f);
}

TEST_F(DemoSession, RejectsMissingAmbiguousAndOutOfRangeTargetsWithoutWriting) {
    for (auto text : {"set volume of Spotify to 20%", "set volume of l to 20%"}) {
        EXPECT_FALSE(execute(text).success);
    }
    EXPECT_NE(execute("get volume of l").message.find("Ambiguous"), std::string::npos);
    EXPECT_FALSE(dispatcher.execute({CommandType::SetVolume, "Firefox", 101}).success);
    EXPECT_FLOAT_EQ(backend.getStreams()[0].volume, 0.8f);
    EXPECT_FLOAT_EQ(backend.getStreams()[1].volume, 0.6f);
    EXPECT_FLOAT_EQ(backend.getStreams()[2].volume, 1.f);
}

TEST_F(DemoSession, ReusesDuckingHoldAndRestore) {
    EXPECT_TRUE(execute("focus VLC").success);
    EXPECT_TRUE(execute("simulate VLC on").success);
    tick(20);
    EXPECT_FLOAT_EQ(backend.getStreams()[0].volume, 0.8f); // New modes start with ducking disabled.
    EXPECT_TRUE(execute("enable ducking").success);
    tick(20);
    EXPECT_FLOAT_EQ(backend.getStreams()[0].volume, 0.4f);
    EXPECT_FLOAT_EQ(backend.getStreams()[1].volume, 0.6f);
    EXPECT_FLOAT_EQ(backend.getStreams()[2].volume, 0.5f);

    EXPECT_TRUE(execute("simulate VLC off").success);
    tick(10);
    EXPECT_FLOAT_EQ(backend.getStreams()[0].volume, 0.4f);
    tick(50);
    EXPECT_FLOAT_EQ(backend.getStreams()[0].volume, 0.8f);
    EXPECT_FLOAT_EQ(backend.getStreams()[2].volume, 1.f);
}

TEST_F(DemoSession, ManualSetDisablesDuckingAndBecomesNewBaseline) {
    EXPECT_TRUE(execute("focus VLC").success);
    EXPECT_TRUE(execute("enable ducking").success);
    EXPECT_TRUE(execute("simulate VLC on").success);
    tick(20);
    ASSERT_FLOAT_EQ(backend.getStreams()[0].volume, 0.4f);

    EXPECT_TRUE(execute("set volume of Firefox to 30%").success);
    tick(50);
    EXPECT_FLOAT_EQ(backend.getStreams()[0].volume, 0.3f);
    EXPECT_FLOAT_EQ(backend.getStreams()[2].volume, 1.f);

    EXPECT_TRUE(execute("enable ducking").success);
    tick(20);
    EXPECT_FLOAT_EQ(backend.getStreams()[0].volume, 0.15f);
    EXPECT_TRUE(execute("disable ducking").success);
    EXPECT_FLOAT_EQ(backend.getStreams()[0].volume, 0.3f);
}
