// 固定ステップの時計(FixedStep.h)と、同じ表示の2歩目以降に渡す入力(InputState::carryToNextStep)のテスト。
// 失敗したら行番号を出して 1 を返す
#include "FixedStep.h"
#include "InputState.h"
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

	if (failures == 0) std::cout << "FixedStepTest: OK" << std::endl;
	return failures == 0 ? 0 : 1;
}
