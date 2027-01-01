#pragma once
#include "KeyCode.h"
#include "Vec2.h"
#include "Mouse.h"

struct InputState
{
	char key[256] = { 0 };
	char deltakey[256] = { 0 };
	Mouse mouse;
	inline bool isPressedKey(InputKey key) const
	{
		return this->key[static_cast<int>(key)] != 0;
	}
	inline bool isDownKey(InputKey key) const
	{
		return this->key[static_cast<int>(key)] != 0 && this->deltakey[static_cast<int>(key)] == 0;
	}
	inline bool isUpKey(InputKey key) const
	{
		return this->key[static_cast<int>(key)] == 0 && this->deltakey[static_cast<int>(key)] != 0;
	}
	/// 同じ表示の2歩目以降に渡す入力にする(押した瞬間・離した瞬間・マウスの動きを消す。押しっぱなしは残る)
	inline void carryToNextStep()
	{
		for (int i = 0; i < 256; i++) deltakey[i] = key[i];
		mouse.deltaPosition = { 0, 0 };
		mouse.deltaWheel = 0;
	}
};