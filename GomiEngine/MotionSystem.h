#pragma once
#include "ISystem.h"
#include "MotionComponent.h"

#include <functional>
#include <set>
#include <string>
#include <tuple>

struct MotionClip;

/// <summary>
/// Motion の技を1歩に1フレーム進め、区間の出入り(MotionEvent)と箱の当たり(MotionHitEvent)を world.event() に出す。
/// 出す順は、技を出した Entity → 区間を書いた順 → 相手の Entity の順で毎回同じ。
/// シーンの systems では CollisionSystem の後、SpriteAnimationSystem と当たりを受ける System の前に置く
/// </summary>
class MotionSystem : public ISystem
{
private:
	/// <summary>
	/// ある歩に流れている技の名前とフレーム
	/// </summary>
	struct Moment
	{
		std::string motion;
		int frame = 0;
	};
	using Strike = std::tuple<Entity, int, Entity>; //技を出した Entity, 区間の番号, 当てた相手
	std::set<Strike> struck; //今の区間に入ってから当てた相手(同じ相手に2回出さないため)

	void forget(const std::function<bool(const Strike&)>& match);
	void advance(World& world, Entity e);
	/// <summary>
	/// 前の歩 prev から今の歩 now に進んだ時の、区間の出入り・終わり・絵・当たりを出す。clip は now の技。
	/// 技が終わったら END を出して false を返す(Component は書き換えない)
	/// </summary>
	bool apply(World& world, Entity e, const MotionClip& clip, const Moment& prev, const Moment& now);
public:
	void initialize(World& world) override;
	void update(World& world, int frameCount, float deltaTime) override;
	Json runState(const std::vector<Entity>& order) const override;
	void restoreRunState(const Json& state, const std::vector<Entity>& order) override;
};

/// <summary>
/// name の技を最初から流す(流している技があれば替える。その技の END・EXIT は出ない)。
/// 知らない名前・読めない技・Motion が無い時はエラーを1回ログに出して、今のままにする
/// </summary>
void playMotion(World& world, Entity entity, const std::string& name);

/// <summary>
/// 流している技をやめる(END も、中にいた区間の EXIT も出さない)
/// </summary>
void stopMotion(World& world, Entity entity);

/// <summary>
/// 今のフレームが window という名前の区間の中か(区間の意味はゲームが決める)。流していない時・読めない時は false
/// </summary>
bool inMotionWindow(World& world, Entity entity, const std::string& window);

/// <summary>
/// 何も流していないか。Motion が無い時は false
/// </summary>
bool isMotionFinished(World& world, Entity entity);
