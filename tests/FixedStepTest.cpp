// 固定ステップの時計と1表示ぶんの歩(FixedStep.h)・同じ表示の2歩目以降に渡す入力(InputState::carryToNextStep)・
// 追いつく起動の条件(DebugOptions::allowsCatchUp)のテスト。失敗したら行番号を出して 1 を返す
#include "FixedStep.h"
#include "DebugOptions.h"
#include "InputState.h"
#include "Project.h"
#include "SystemRegistry.h"
#include "WorldManager.h"
#include <filesystem>
#include <fstream>
#include <iostream>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::cerr << "FAIL line " << __LINE__ << ": " #cond << std::endl; failures++; } } while (0)

static const double STEP = 1.0 / TARGET_FPS;

// 最初の1回(経過を見ない)を済ませた時計
static FixedStepClock startedClock()
{
	FixedStepClock clock;
	clock.advance(STEP);
	return clock;
}

static void testSteadyDisplay()
{
	FixedStepClock clock;
	bool always1 = true;
	for (int i = 0; i < 600; i++) always1 = always1 && clock.advance(STEP) == 1;
	CHECK(always1);
}

static void testJitterIsNotCopiedToSteps()
{
	FixedStepClock clock = startedClock();
	CHECK(clock.advance(0.0155) == 1);
	CHECK(clock.advance(0.0178) == 1);

	// 揺れが続いても、平均が 1/60 秒なら余分に歩かない
	bool always1 = true;
	for (int i = 0; i < 600; i++) always1 = always1 && clock.advance(i % 2 ? STEP + 0.002 : STEP - 0.002) == 1;
	CHECK(always1);
}

static void testLateDisplayCatchesUp()
{
	// 1/30 秒かかった表示は2歩。返したら遅れは残らない
	FixedStepClock clock = startedClock();
	CHECK(clock.advance(1.0 / 30) == 2);
	CHECK(clock.advance(STEP) == 1);

	// 1/30 秒の表示が続いても毎回2歩(割り算の誤差で1歩や3歩が混ざらない)
	bool always2 = true;
	for (int i = 0; i < 600; i++) always2 = always2 && clock.advance(1.0 / 30) == 2;
	CHECK(always2);

	// 1歩に足りない遅れは捨てずに貯め、1歩ぶんになった表示で返す
	FixedStepClock slow = startedClock();
	CHECK(slow.advance(STEP * 1.6) == 1);
	CHECK(slow.advance(STEP * 1.6) == 2);

	// 早い表示が続いても先払いにはならない(遅れは 0 より下にならない)
	FixedStepClock fast = startedClock();
	for (int i = 0; i < 10; i++) CHECK(fast.advance(STEP * 0.5) == 1);
	CHECK(fast.advance(1.0 / 30) == 2);
}

static void testLongStopIsCapped()
{
	FixedStepClock clock = startedClock();
	CHECK(clock.advance(1.0) == 1 + MAX_CATCHUP_STEPS);
	CHECK(clock.advance(STEP) == 1);

	// 上限ちょうどは全部返し、上限を超えた時は1歩に足りない端数も捨てる
	CHECK(clock.advance(STEP * (1 + MAX_CATCHUP_STEPS)) == 1 + MAX_CATCHUP_STEPS);
	CHECK(clock.advance(STEP * (2.9 + MAX_CATCHUP_STEPS)) == 1 + MAX_CATCHUP_STEPS);
	CHECK(clock.advance(STEP * 1.5) == 1);
}

static void testFirstDisplayIgnoresElapsed()
{
	FixedStepClock clock;
	CHECK(clock.advance(1.0) == 1);
	CHECK(clock.advance(STEP) == 1);
}

static void testResetIgnoresLoadingTime()
{
	FixedStepClock clock = startedClock();
	CHECK(clock.advance(STEP * 1.6) == 1); // 遅れを貯めておく
	clock.reset();
	CHECK(clock.advance(0.15) == 1);
	CHECK(clock.advance(STEP) == 1);
	CHECK(clock.advance(STEP * 1.6) == 1); // reset の前の遅れが残っていれば 2 になる
}

static void testCustomStepAndCatchUp()
{
	FixedStepClock clock(0.1, 1);
	clock.advance(0.1);
	CHECK(clock.advance(0.2) == 2);
	CHECK(clock.advance(1.0) == 2);

	FixedStepClock never(0.1, 0);
	never.advance(0.1);
	CHECK(never.advance(1.0) == 1);
}

static void testCarryToNextStep()
{
	InputState input;
	const int down = static_cast<int>(InputKey::KEY_Z), held = static_cast<int>(InputKey::KEY_D), up = static_cast<int>(InputKey::KEY_A);
	input.key[down] = 1;
	input.key[held] = input.deltakey[held] = 1;
	input.deltakey[up] = 1;
	input.mouse.position = { 30, 40 };
	input.mouse.deltaPosition = { 3, 4 };
	input.mouse.totalWheel = 5;
	input.mouse.deltaWheel = 2;
	CHECK(input.isDownKey(InputKey::KEY_Z) && input.isUpKey(InputKey::KEY_A));

	input.carryToNextStep();

	// 押した瞬間・離した瞬間は消え、押しっぱなしは届く
	CHECK(!input.isDownKey(InputKey::KEY_Z) && input.isPressedKey(InputKey::KEY_Z));
	CHECK(!input.isDownKey(InputKey::KEY_D) && input.isPressedKey(InputKey::KEY_D));
	CHECK(!input.isUpKey(InputKey::KEY_A) && !input.isPressedKey(InputKey::KEY_A));
	// マウスは動きとホイールだけ消え、位置と合計は残る
	CHECK(input.mouse.deltaPosition.x == 0 && input.mouse.deltaPosition.y == 0 && input.mouse.deltaWheel == 0);
	CHECK(input.mouse.position.x == 30 && input.mouse.position.y == 40 && input.mouse.totalWheel == 5);
}

// ---- 本体のループと同じ組み合わせ(時計・1表示ぶんの歩・本物の WorldManager)

struct Probe
{
	int steps = 0;     //World が進んだ回数(シーンを切り替えても数え続ける)
	int downs = 0;     //押した瞬間が届いた回数
	int held = 0;      //押しっぱなしが届いた回数
	std::string change; //次の1歩で切り替えを頼むシーン
};
static Probe probe;

class ProbeSystem : public ISystem
{
public:
	void initialize(World&) override {}
	void update(World& world, int, float) override
	{
		probe.steps++;
		if (world.getInputState().isDownKey(InputKey::KEY_Z)) probe.downs++;
		if (world.getInputState().isPressedKey(InputKey::KEY_Z)) probe.held++;
		world.getRenderQueue().addCommand(RenderCommand());
		if (!probe.change.empty()) EventBus::getInstance().emit(Event::World_Change, std::exchange(probe.change, std::string()));
	}
};

// シーンが A と B の2つあるプロジェクトを作って開く
static std::filesystem::path openProbeProject()
{
	namespace fs = std::filesystem;
	fs::path root = fs::temp_directory_path() / "gomi_fixed_step_test";
	fs::remove_all(root);
	fs::create_directories(root / "assets" / "scenes");
	std::ofstream(root / "project.json") << R"({ "startScene": "A" })";
	for (const char* scene : { "A.json", "B.json" })
		std::ofstream(root / "assets" / "scenes" / scene) << R"({ "systems": ["ProbeSystem"], "entities": [] })";
	SystemRegistry::getInstance().add<ProbeSystem>("ProbeSystem");
	Project::getInstance().open(root);
	return root;
}

struct Display
{
	InputState input;
	RenderQueue render;
	AudioQueue audio;
	ResourceStore resources;
	WorldManager world{ input, render, audio, resources };
	FixedStepClock clock;
	int knownBuilds = 0;

	Display()
	{
		probe = Probe();
		world.initialize();
	}
	// 前の表示から elapsed 秒たった表示を1回。進めた歩数を返す
	int show(double elapsed)
	{
		render.clear();
		return runSteps(clock.advance(elapsed), clock, knownBuilds, input, render, [this] {
			world.update(static_cast<float>(STEP));
			return world.getWorldBuildCount();
		});
	}
	// 起動して最初の2回(どちらも経過を見ない)を済ませる
	void start()
	{
		CHECK(show(1.0) == 1);
		CHECK(show(1.0) == 1); // 最初の描画で止まった分も追いつかない
		CHECK(show(STEP) == 1);
		probe = Probe();
	}
};

static void testLateDisplayMovesWorldTwice()
{
	Display d;
	d.start();
	d.input.key[static_cast<int>(InputKey::KEY_Z)] = 1; // この表示で押した
	CHECK(d.show(1.0 / 30) == 2);
	CHECK(probe.steps == 2);
	CHECK(probe.downs == 1);
	CHECK(probe.held == 2);
	CHECK(d.render.getCommands().size() == 1); // 描くのは最後の歩だけ
}

static void testSceneChangeDoesNotCatchUp()
{
	Display d;
	d.start();
	probe.change = "B";
	CHECK(d.show(STEP) == 1); // 頼んだ表示
	CHECK(d.show(STEP) == 1); // 切り替えた表示
	CHECK(d.world.getCurrentScene() == "B");
	CHECK(d.show(0.15) == 1); // 読み込みの時間が入る表示
	CHECK(d.show(STEP) == 1);
	CHECK(d.show(1.0 / 30) == 2); // その後はまた追いつく
}

static void testWorldBuildCount()
{
	Display d;
	CHECK(d.world.getWorldBuildCount() == 1);
	d.world.update(static_cast<float>(STEP));
	CHECK(d.world.getWorldBuildCount() == 1);
	EventBus::getInstance().emit(Event::World_Change, std::string("A")); // 今と同じシーン
	d.world.update(static_cast<float>(STEP));
	CHECK(d.world.getWorldBuildCount() == 2);
	EventBus::getInstance().emit(Event::World_Change, std::string("NoSuchScene"));
	d.world.update(static_cast<float>(STEP));
	CHECK(d.world.getWorldBuildCount() == 2 && d.world.getCurrentScene() == "A");
}

static void testSameSceneChangeEndsDisplay()
{
	Display d;
	d.start();
	EventBus::getInstance().emit(Event::World_Change, std::string("A")); // 次の歩の頭で切り替わる
	CHECK(d.show(1.0 / 30) == 1);
	CHECK(probe.steps == 1);
	CHECK(d.show(0.15) == 1);
	CHECK(d.show(STEP) == 1);

	// 無いシーンへの切り替えは作り直さないので、残りの歩をやめない
	EventBus::getInstance().emit(Event::World_Change, std::string("NoSuchScene"));
	CHECK(d.show(1.0 / 30) == 2);
}

static void testAllowsCatchUp()
{
	auto allows = [](std::vector<std::string> args) {
		args.insert(args.begin(), "g");
		DebugOptions d;
		CHECK(!d.parse(args));
		return d.allowsCatchUp();
	};
	CHECK(allows({}));
	CHECK(allows({ "--world", "A", "--frames", "10", "--key", "5:Z", "--seed", "1" }));
	CHECK(!allows({ "--screenshot", "10:a.png" }));
	CHECK(!allows({ "--record", "r.json" }));
	CHECK(!allows({ "--replay", "r.json" }));
	CHECK(!allows({ "--fixed-dt", "60" }));
	CHECK(!allows({ "--no-wait" }));
}

int main()
{
	testSteadyDisplay();
	testJitterIsNotCopiedToSteps();
	testLateDisplayCatchesUp();
	testLongStopIsCapped();
	testFirstDisplayIgnoresElapsed();
	testResetIgnoresLoadingTime();
	testCustomStepAndCatchUp();
	testCarryToNextStep();
	testAllowsCatchUp();

	const auto project = openProbeProject();
	testLateDisplayMovesWorldTwice();
	testSceneChangeDoesNotCatchUp();
	testWorldBuildCount();
	testSameSceneChangeEndsDisplay();
	std::error_code ec;
	std::filesystem::remove_all(project, ec);

	if (failures == 0) std::cout << "FixedStepTest: OK" << std::endl;
	return failures == 0 ? 0 : 1;
}
