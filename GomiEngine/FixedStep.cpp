#include "FixedStep.h"
#include "EventBus.h"
#include "InputState.h"
#include "RenderQueue.h"

#include <algorithm>
#include <cmath>

namespace
{
	//ちょうど1歩ぶんの遅れを、引き算の誤差で1歩に足りないと見ないための幅(歩)
	constexpr double ROUNDING = 1e-6;
}

FixedStepClock::FixedStepClock(double step, int maxCatchUp) : step(step), maxCatchUp(maxCatchUp) {}

int FixedStepClock::advance(double elapsedSeconds)
{
	if (ignoreNext)
	{
		ignoreNext = false;
		return 1;
	}

	lag = std::max(0.0, lag + elapsedSeconds - step);
	const double late = std::floor(lag / step + ROUNDING);
	if (late > maxCatchUp)
	{
		lag = 0; //返しきれない遅れは捨てる(早送りにしない)
		return 1 + maxCatchUp;
	}
	lag = std::max(0.0, lag - late * step);
	return 1 + static_cast<int>(late);
}

void FixedStepClock::reset()
{
	lag = 0;
	ignoreNext = true;
}

int runSteps(int steps, FixedStepClock& clock, int& knownBuilds, InputState& input, RenderQueue& renderQueue, const std::function<int()>& step)
{
	for (int i = 0; i < steps; i++)
	{
		if (i > 0)
		{
			renderQueue.clear(); //描画の命令は歩ごとに積まれるので、最後の歩の分だけ描く
			EventBus::getInstance().cleanup();
			input.carryToNextStep();
		}
		const int builds = step();
		if (builds != knownBuilds)
		{
			knownBuilds = builds;
			clock.reset();
			return i + 1;
		}
	}
	return steps;
}
