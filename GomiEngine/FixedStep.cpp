#include "FixedStep.h"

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
