#pragma once
// モーションの試作(docs/loop-action.md の段階1-2 をエンジンを変えずに game/ だけで作ったもの)。
// 仮: エンジンに MotionSystem が入ったら、このプロジェクトごと消す。形と名前は設計書に合わせてある
#include "GameCode.h"

#include <array>
#include <map>
#include <string>
#include <vector>

struct FrameWindow { std::string name; int from = 0; int to = 0; };
inline bool inFrameWindow(const FrameWindow& w, int frame) { return w.from <= frame && frame <= w.to; }

struct MotionWindow
{
	FrameWindow range;
	bool hasBox = false;
	std::array<float, 4> box = { 0, 0, 0, 0 }; //Transform.position からの [x, y, 幅, 高さ]
	TagSet tag;
};

struct MotionClip
{
	int frames = 0;
	std::string clip;
	std::vector<MotionWindow> windows;
	/// <summary>知らない項目・範囲の間違いは source つきの例外</summary>
	static MotionClip parse(const Json& json, const std::string& source);
	/// <summary>読めなければ警告を1回出して nullptr</summary>
	static const MotionClip* load(const AssetID& path);
};

struct MotionComponent
{
	std::map<std::string, std::string> motions; //名前 → パス
	std::string motion;  //今流している名前(空なら何もしない)
	int frame = 0;       //今のフレーム(1 〜 frames)。0 は始めた直後
	bool flipX = false;
	float mirrorX = 0;   //返す時の軸。Transform.position.x からのずれ
	bool paused = false;
};

enum class MotionPhase : uint8_t { START, ENTER, EXIT, END };
struct MotionEvent { Entity self; std::string motion; std::string window; MotionPhase phase; };
struct MotionHitEvent { Entity self; Entity other; std::string motion; std::string window; };

/// <summary>
/// 仮: WorldEventBus に足せない(エンジンを変えない)ので、この DLL の中の置き場で渡す。MotionSystem が歩の頭で空にする
/// </summary>
struct MotionBus
{
	std::vector<MotionEvent> motions;
	std::vector<MotionHitEvent> hits;
	static MotionBus& get();
};

void playMotion(World& world, Entity entity, const std::string& name);
void stopMotion(World& world, Entity entity);
bool inMotionWindow(World& world, Entity entity, const std::string& window);
bool isMotionFinished(World& world, Entity entity);
/// <summary>今のフレームで出ている箱(向きを返した後)。当たりと、見えるように描くのとで同じ物を使う</summary>
std::vector<std::pair<int, Box>> activeMotionBoxes(World& world, Entity entity);
