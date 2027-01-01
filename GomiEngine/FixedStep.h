#pragma once
#include "Const.h"
#include <functional>

struct InputState;
class RenderQueue;

/// 1表示で World を何歩進めるかを決める時計(窓なしで試せる。本体とエディタの両方が使う)。
/// 1表示1歩が基本で、遅れが1歩ぶん貯まった表示だけ余分に歩いて返す。早い表示で歩を抜くことは無い
class FixedStepClock
{
public:
	explicit FixedStepClock(double step = 1.0 / TARGET_FPS, int maxCatchUp = MAX_CATCHUP_STEPS);

	/// 前の表示からの実測の秒を渡し、この表示で World を進める回数(1 〜 1 + maxCatchUp)を返す。
	/// 作った直後と reset() の後の最初の1回は、渡された秒を見ずに 1 を返す(遅れも貯めない)
	int advance(double elapsedSeconds);

	/// 貯めた遅れを捨て、次の advance に経過を見させない(World を作り直した表示・歩が進まなかった表示で呼ぶ)
	void reset();

private:
	double step;
	int maxCatchUp;
	double lag = 0; //まだ返していない遅れ(秒)。0 より下にはしない
	bool ignoreNext = true;
};

/// 1表示ぶんの歩を回す(本体とエディタの普通の再生の両方が使う)。進めた歩数を返す。
/// step は World を1歩進め、World を作り直した回数(getWorldBuildCount)を返す。音の命令は step の中で積む(捨てない)。
/// - 2歩目以降の前に、前の歩の描画の命令を捨て、EventBus を片付け、input を carryToNextStep にする
/// - 作り直した回数が knownBuilds と変わったら、覚え直して clock を reset し、残りの歩をやめる(読み込みの時間を追いつかない)
int runSteps(int steps, FixedStepClock& clock, int& knownBuilds, InputState& input, RenderQueue& renderQueue, const std::function<int()>& step);
