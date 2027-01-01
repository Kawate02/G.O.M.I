#pragma once
#include <memory>
#include "Const.h"
#include "IWindow.h"
#include "IInput.h"
#include "IDrawer.h"
#include "IAudioBackend.h"
#include "SettingManager.h"

#include "WorldManager.h"

#include "Renderer.h"
#include "RenderQueue.h"

#include "AudioPlayer.h"
#include "AudioQueue.h"

#include "EventRequest.h"
#include "DebugOptions.h"
#include "FixedStep.h"
#include "Replay.h"
#include "GameModule.h"

#include <optional>

class Game
{
private:
	//ゲームのコード(GomiGame.dll)。World より後に消えるよう先に置く
	GameModule gameModule;
    EventRequest<int> quitRequest{Event::Game_Quit};
    EventRequest<AudioCommand> audioRequest{Event::Audio_Play};
	GameSettings settings;
    std::unique_ptr<IWindow> window;
    std::unique_ptr<IInput> input;
    std::unique_ptr<IDrawer> drawer;
    std::unique_ptr<IAudioBackend> audioBackend;

    InputState inputState;
	Renderer renderer;
	RenderQueue renderQueue;
	AudioPlayer audioPlayer;
	AudioQueue audioQueue;

    ResourceStore resources; //シーンをまたいで残るデータ。World より先に置く(World が参照する)
    WorldManager world;
    DebugOptions debug;
    std::optional<ReplayPlayer> replayPlayer;
    std::optional<ReplayCheck> replayCheck;
    std::optional<ReplayRecorder> recorder;
    std::string replayName;
    std::string firstScene; //記録に書く、始めたシーン

    void startReplay();
    int finishReplay(int lastFrame);
public:
    Game(std::unique_ptr<IWindow> w,
        std::unique_ptr<IInput> i,
        std::unique_ptr<IDrawer> d,
        std::unique_ptr<IAudioBackend> a)
        : settings(), window(std::move(w)), input(std::move(i)), drawer(std::move(d)), audioBackend(std::move(a)), world(inputState, renderQueue, audioQueue, resources) {}

    /// <summary>
    /// 終了コードを返す(記録の再生で基準と違えば 1)
    /// </summary>
    int run();
    void init();
    inline void setDebugOptions(const DebugOptions& options) { debug = options; }
};
