#pragma once
// モーションの試作(docs/loop-action.md の段階1-2 を game/ で作ったもの)。技の JSON・queryBox・イベントはエンジンの物を使う。
// 仮: エンジンに MotionSystem が入ったら、このプロジェクトごと消す。形と名前は設計書に合わせてある
#include "GameCode.h"
#include "MotionClip.h"

#include <map>
#include <string>
#include <vector>

struct MotionComponent
{
	std::map<std::string, std::string> motions; //名前 → パス
	std::string motion;  //今流している名前(空なら何もしない)
	int frame = 0;       //今のフレーム(1 〜 frames)。0 は始めた直後
	bool flipX = false;
	float mirrorX = 0;   //返す時の軸。Transform.position.x からのずれ
	bool paused = false;
};

void playMotion(World& world, Entity entity, const std::string& name);
void stopMotion(World& world, Entity entity);
bool inMotionWindow(World& world, Entity entity, const std::string& window);
bool isMotionFinished(World& world, Entity entity);
/// <summary>今のフレームで出ている箱(向きを返した後)。当たりと、見えるように描くのとで同じ物を使う</summary>
std::vector<std::pair<int, Box>> activeMotionBoxes(World& world, Entity entity);
