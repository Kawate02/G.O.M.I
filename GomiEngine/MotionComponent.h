#pragma once

#include <map>
#include <string>

/// <summary>
/// 技(assets/motions/*.json)を1フレームずつ流す。技の名前とパスの表を持ち、今どれの何フレーム目かだけを覚える。
/// 進めるのは MotionSystem。流す・やめる・聞くのは MotionSystem.h の関数
/// </summary>
struct MotionComponent
{
	std::map<std::string, std::string> motions; //名前 → パス(例: "slash": "motions/slash.json")
	std::string motion;                         //今流している名前(空なら何もしない)
	int frame = 0;                              //今のフレーム(1 〜 frames)。0 は始めた直後でまだ進んでいない
	bool flipX = false;                         //箱を左右に返すか(向き。ゲームが書く)
	float mirrorX = 0;                          //返す時の軸。Transform.position.x からのずれ(絵を Renderer.flipX で返すなら「1コマの幅 × 横の scale ÷ 2」)
	bool paused = false;                        //true の間はフレームを進めない
};
