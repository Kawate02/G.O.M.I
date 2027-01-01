#pragma once
#include "Entity.h"

#include <cstdint>
#include <string>

/// <summary>
/// START: 技の1フレーム目。ENTER: 区間の最初のフレーム。EXIT: 区間の最後の次のフレーム。END: 技が最後まで流れた
/// </summary>
enum class MotionPhase : uint8_t
{
	START,
	ENTER,
	EXIT,
	END
};

/// <summary>
/// 技の始まり・終わりと、区間の出入り。START・END は window が空。
/// 受け取り方: world.event().motions()(出た順)か world.event().motionsOf(e)。フレームの終わりに消える
/// </summary>
struct MotionEvent
{
	Entity self;
	std::string motion;
	std::string window;
	MotionPhase phase = MotionPhase::START;
};

/// <summary>
/// self の技の区間 window の箱が other に当たった。受け取り方: world.event().motionHits()(出た順)。フレームの終わりに消える
/// </summary>
struct MotionHitEvent
{
	Entity self;
	Entity other;
	std::string motion;
	std::string window;
};
