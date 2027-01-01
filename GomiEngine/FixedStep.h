#pragma once
#include "Const.h"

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
