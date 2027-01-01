#pragma once
#include "Entity.h"
#include "CollisionRule.h"
#include "Vec3.h"
#include "Cell.h"
#include "CellHash.h"
#include <functional>
#include <optional>
#include <vector>
#include <unordered_map>
#include "ComponentType.h"

#define CELL_SIZE 128
class World;

struct CollisionHit
{
	std::vector<Entity> entities;
};
struct Box
{
	Vec3 min;
	Vec3 max;
};
struct Sphere
{
	Vec3 center;
	float radius;
};

/// <summary>
/// 毎フレーム全コライダーを3Dのグリッドに登録し、周りのマスだけを調べて当たりを返す
/// </summary>
class CollisionContext
{
private:
	std::unordered_map<Cell, std::vector<Entity>> grid;
	Box makeBox(const TransformComponent& tf, const CollisionComponent& col, const Vec3& postmove = {});
	Sphere makeSphere(const TransformComponent& tf, const CollisionComponent& col, const Vec3& postmove = {});
	Box bounds(const TransformComponent& tf, const CollisionComponent& col, const Vec3& postmove = {});
	/// <summary>
	/// area の周りのマスにいる、otherTag を持つ Entity のうち touching が true のものを、見つけた順で返す(queryAt と queryBox が使う)
	/// </summary>
	std::vector<Entity> search(World& world, const Box& area, TagSet otherTag, std::optional<Entity> ignore,
		const std::function<bool(const TransformComponent&, const CollisionComponent&)>& touching);
public:
	static bool checkAABB(const Box& box1, const Box& box2);
	static bool checkSphere(const Sphere& sphere1, const Sphere& sphere2);
	static bool checkSphereAABB(const Sphere& sphere, const Box& box);
	void createGrid(World& world);
	/// <summary>
	/// self(selfTag を持っていること)を postmove だけ動かした位置で、otherTag を持つ Entity と重なるものを返す
	/// </summary>
	CollisionHit queryAt(World& world, const Entity& self, TagSet selfTag, TagSet otherTag, const Vec3& postmove = {});
	/// <summary>
	/// box と重なる、otherTag を持つ Entity を Entity の順(ID → 世代)で返す。ignore を渡すと、その Entity は結果に入れない
	/// (「無し」は nullopt。Entity{} は {0,0} で、World が最初に作る本物の Entity と同じなので既定値にしない)
	/// </summary>
	CollisionHit queryBox(World& world, const Box& box, TagSet otherTag, std::optional<Entity> ignore = std::nullopt);
	/// <summary>
	/// self を postmove だけ動かした位置が、BLOCK のルール(self が a なら b、b なら a)の相手と重なるか
	/// </summary>
	bool blocked(World& world, const Entity& self, const Vec3& postmove = {});
};
