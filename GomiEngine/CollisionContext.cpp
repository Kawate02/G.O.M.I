#include "CollisionContext.h"
#include "World.h"

namespace
{
	/// <summary>
	/// 1軸の重なり。どちらかの厚さが 0 の軸は境目に触れていれば重なりとみなす(2D を z = 0 で表すため)
	/// </summary>
	bool overlapAxis(float aMin, float aMax, float bMin, float bMax)
	{
		if (aMin == aMax || bMin == bMax) return aMin <= bMax && aMax >= bMin;
		return aMin < bMax && aMax > bMin;
	}
}

Box CollisionContext::makeBox(const TransformComponent& tf, const CollisionComponent& col, const Vec3& postmove)
{
	Vec3 min = tf.position + postmove + col.offset;
	return { min, min + col.size };
}

Sphere CollisionContext::makeSphere(const TransformComponent& tf, const CollisionComponent& col, const Vec3& postmove)
{
	return { tf.position + postmove + col.offset, col.radius };
}

Box CollisionContext::bounds(const TransformComponent& tf, const CollisionComponent& col, const Vec3& postmove)
{
	if (col.type == CollisionType::BOX) return makeBox(tf, col, postmove);
	Sphere s = makeSphere(tf, col, postmove);
	Vec3 r(s.radius, s.radius, s.radius);
	return { s.center - r, s.center + r };
}

bool CollisionContext::checkAABB(const Box& box1, const Box& box2)
{
	return overlapAxis(box1.min.x, box1.max.x, box2.min.x, box2.max.x)
		&& overlapAxis(box1.min.y, box1.max.y, box2.min.y, box2.max.y)
		&& overlapAxis(box1.min.z, box1.max.z, box2.min.z, box2.max.z);
}

bool CollisionContext::checkSphere(const Sphere& sphere1, const Sphere& sphere2)
{
	Vec3 dist = sphere1.center - sphere2.center;
	float r = sphere1.radius + sphere2.radius;
	return dist.lengthSq() <= r * r;
}

bool CollisionContext::checkSphereAABB(const Sphere& sphere, const Box& box)
{
	Vec3 closest(std::clamp(sphere.center.x, box.min.x, box.max.x),
		std::clamp(sphere.center.y, box.min.y, box.max.y),
		std::clamp(sphere.center.z, box.min.z, box.max.z));
	return (sphere.center - closest).lengthSq() <= sphere.radius * sphere.radius;
}

void CollisionContext::createGrid(World& world)
{
	grid.clear();
	auto& collisions = world.getComponentManager().getComponentArray<CollisionComponent>();
	auto& transforms = world.getComponentManager().getComponentArray<TransformComponent>();

	for (auto i = 0; i < collisions.getComponentCount(); i++)
	{
		Entity e = { collisions.getEntityId(i), collisions.getGeneration(i) };
		if (!world.alive(e)) continue;
		Box b = bounds(transforms.getComponent(e), collisions.getComponent(e));
		for (auto& c : toCell(b.min, b.max - b.min, CELL_SIZE))
		{
			grid[c].push_back(e);
		}
	}
}

bool CollisionContext::blocked(World& world, const Entity& self, const Vec3& postmove)
{
	auto& tags = world.getComponentManager().getComponentArray<EntityTagComponent>();
	if (!tags.hasComponent(self)) return false;
	TagSet mine = tags.getComponent(self).tags;
	for (auto& [id, rule] : CollisionRules::getInstance().all())
	{
		if (rule.kind != CollisionKind::BLOCK) continue;
		if (mine.has(rule.a) && !queryAt(world, self, rule.a, rule.b, postmove).entities.empty()) return true;
		if (mine.has(rule.b) && !queryAt(world, self, rule.b, rule.a, postmove).entities.empty()) return true;
	}
	return false;
}

CollisionHit CollisionContext::queryAt(World& world, const Entity& self, TagSet selfTag, TagSet otherTag, const Vec3& postmove)
{
	auto& tags = world.getComponentManager().getComponentArray<EntityTagComponent>();
	auto& collision = world.getComponentManager().getComponentArray<CollisionComponent>();
	if (!tags.hasComponent(self) || !tags.getComponent(self).has(selfTag) || !collision.hasComponent(self))
	{
		return {}; //自分がタグを持っていなければ何にも当たらない
	}
	auto& selftf = world.getComponentManager().getComponentArray<TransformComponent>().getComponent(self);
	auto& selfcol = collision.getComponent(self);
	return { search(world, bounds(selftf, selfcol, postmove), otherTag, self, [&](const TransformComponent& othertf, const CollisionComponent& othercol)
		{
			bool selfSphere = selfcol.type == CollisionType::SPHERE;
			bool otherSphere = othercol.type == CollisionType::SPHERE;
			if (selfSphere && otherSphere) return checkSphere(makeSphere(selftf, selfcol, postmove), makeSphere(othertf, othercol));
			if (!selfSphere && !otherSphere) return checkAABB(makeBox(selftf, selfcol, postmove), makeBox(othertf, othercol));
			if (selfSphere) return checkSphereAABB(makeSphere(selftf, selfcol, postmove), makeBox(othertf, othercol));
			return checkSphereAABB(makeSphere(othertf, othercol), makeBox(selftf, selfcol, postmove));
		}) };
}

CollisionHit CollisionContext::queryBox(World& world, const Box& box, TagSet otherTag, std::optional<Entity> ignore)
{
	CollisionHit hit = { search(world, box, otherTag, ignore, [&](const TransformComponent& othertf, const CollisionComponent& othercol)
		{
			if (othercol.type == CollisionType::SPHERE) return checkSphereAABB(makeSphere(othertf, othercol), box);
			return checkAABB(box, makeBox(othertf, othercol));
		}) };
	std::sort(hit.entities.begin(), hit.entities.end());
	return hit;
}

std::vector<Entity> CollisionContext::search(World& world, const Box& area, TagSet otherTag, std::optional<Entity> ignore,
	const std::function<bool(const TransformComponent&, const CollisionComponent&)>& touching)
{
	std::vector<Entity> found;
	auto& tags = world.getComponentManager().getComponentArray<EntityTagComponent>();
	auto& collision = world.getComponentManager().getComponentArray<CollisionComponent>();
	auto& tf = world.getComponentManager().getComponentArray<TransformComponent>();

	//area が入るマスと、その周り(上下左右前後の 27 マス)を調べる
	std::vector<Entity> visited;
	for (auto& c : toCell(area.min, area.max - area.min, CELL_SIZE))
	{
		for (int dz = -1; dz <= 1; dz++)
		for (int dy = -1; dy <= 1; dy++)
		for (int dx = -1; dx <= 1; dx++)
		{
			auto it = grid.find({ c.x + dx, c.y + dy, c.z + dz });
			if (it == grid.end()) continue;
			for (auto& otherE : it->second)
			{
				if (ignore && otherE == *ignore) continue;//自分自身は無視
				if (std::find(visited.begin(), visited.end(), otherE) != visited.end()) continue;//既に見たエンティティは無視
				if (!world.alive(otherE)) continue;//生きてないエンティティは無視
				visited.push_back(otherE);
				if (!tags.hasComponent(otherE) || !tags.getComponent(otherE).has(otherTag) || !collision.hasComponent(otherE)) continue;//タグが合わない
				if (touching(tf.getComponent(otherE), collision.getComponent(otherE))) found.push_back(otherE);
			}
		}
	}
	return found;
}
