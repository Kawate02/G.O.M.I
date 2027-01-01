#include "Motion.h"

#include <algorithm>
#include <set>
#include <tuple>

namespace
{
	MotionComponent* find(World& world, Entity e)
	{
		auto& motions = world.getComponentManager().getComponentArray<MotionComponent>();
		return world.alive(e) && motions.hasComponent(e) ? &motions.getComponent(e) : nullptr;
	}

	const MotionClip* current(const MotionComponent& m)
	{
		auto it = m.motions.find(m.motion);
		return it == m.motions.end() ? nullptr : MotionClip::load(it->second);
	}

	/// <summary>tag と TRIGGER のルールで組になっているタグ全部</summary>
	TagSet opponents(TagSet tag)
	{
		TagSet result;
		for (auto& [id, rule] : CollisionRules::getInstance().all())
		{
			if (rule.kind != CollisionKind::TRIGGER) continue;
			if (tag.has(rule.a)) result = result | rule.b;
			if (tag.has(rule.b)) result = result | rule.a;
		}
		return result;
	}
}

void playMotion(World& world, Entity entity, const std::string& name)
{
	MotionComponent* m = find(world, entity);
	if (!m || !m->motions.count(name))
	{
		AssetDatabase::getInstance().warnOnce("playMotion:" + name, "playMotion: no Motion or unknown name \"" + name + "\"");
		return;
	}
	m->motion = name;
	m->frame = 0;
}

void stopMotion(World& world, Entity entity)
{
	if (MotionComponent* m = find(world, entity)) { m->motion.clear(); m->frame = 0; }
}

bool inMotionWindow(World& world, Entity entity, const std::string& window)
{
	MotionComponent* m = find(world, entity);
	const MotionClip* clip = m ? current(*m) : nullptr;
	return clip && std::any_of(clip->windows.begin(), clip->windows.end(), [&](auto& w) { return w.range.name == window && inFrameWindow(w.range, m->frame); });
}

bool isMotionFinished(World& world, Entity entity)
{
	MotionComponent* m = find(world, entity);
	return m && m->motion.empty();
}

std::vector<std::pair<int, Box>> activeMotionBoxes(World& world, Entity entity)
{
	std::vector<std::pair<int, Box>> result;
	MotionComponent* m = find(world, entity);
	const MotionClip* clip = m ? current(*m) : nullptr;
	if (!clip) return result;
	const Vec3 pos = world.getComponentManager().getComponentArray<TransformComponent>().getComponent(entity).position;
	for (size_t i = 0; i < clip->windows.size(); i++)
	{
		const MotionWindow& w = clip->windows[i];
		if (!w.box || !inFrameWindow(w.range, m->frame)) continue;
		//x を返す: 軸 mirrorX から同じだけ反対側へ
		float x = m->flipX ? 2 * m->mirrorX - (*w.box)[0] - (*w.box)[2] : (*w.box)[0];
		Vec3 min(pos.x + x, pos.y + (*w.box)[1], pos.z);
		result.push_back({ static_cast<int>(i), Box{ min, min + Vec3((*w.box)[2], (*w.box)[3], 0) } });
	}
	return result;
}

/// <summary>
/// 技のフレームを1歩に1つ進め、区間の出入りと当たりを World の event() に出す。
/// 区間に入ってから当てた相手(struck)だけは System が持ち、巻き戻しでは保存した順の番号で覚える
/// </summary>
class MotionSystem : public ISystem
{
private:
	using Strike = std::tuple<Entity, int, Entity>; //技を出した Entity, 区間の番号, 当てた相手
	std::set<Strike> struck;

	template <typename Pred>
	void forget(Pred pred) { std::erase_if(struck, pred); }

public:
	void initialize(World&) override { struck.clear(); }

	Json runState(const std::vector<Entity>& order) const override
	{
		auto indexOf = [&](Entity e) { return static_cast<int>(std::find(order.begin(), order.end(), e) - order.begin()); };
		const int none = static_cast<int>(order.size());
		Json result = Json::array();
		for (auto& [self, window, other] : struck)
		{
			int a = indexOf(self), b = indexOf(other);
			if (a != none && b != none) result.push_back({ a, window, b });
		}
		return result;
	}

	void restoreRunState(const Json& state, const std::vector<Entity>& order) override
	{
		struck.clear();
		for (auto& s : state)
		{
			size_t a = s.at(0).get<size_t>(), b = s.at(2).get<size_t>();
			if (a < order.size() && b < order.size()) struck.insert({ order[a], s.at(1).get<int>(), order[b] });
		}
	}

	void update(World& world, int, float) override
	{
		auto& cm = world.getComponentManager();
		std::vector<Entity> entities;
		cm.each<MotionComponent, TransformComponent>([&](Entity e) { if (world.alive(e)) entities.push_back(e); });
		std::sort(entities.begin(), entities.end());
		for (Entity e : entities) advance(world, e);
	}

private:
	void advance(World& world, Entity e)
	{
		auto& bus = world.event();
		auto& cm = world.getComponentManager();
		auto& m = cm.getComponentArray<MotionComponent>().getComponent(e);
		const MotionClip* clip = m.motion.empty() ? nullptr : current(m);
		if (!clip) { forget([&](const Strike& s) { return std::get<0>(s) == e; }); return; }
		if (m.paused) return;

		m.frame++;
		if (m.frame == 1)
		{
			//頭から流し直した時に、前の技で当てた相手を引き継がない(1フレーム目から当たる区間でも効くように)
			forget([&](const Strike& s) { return std::get<0>(s) == e; });
			bus.emit(MotionEvent{ e, m.motion, "", MotionPhase::START });
		}
		for (size_t i = 0; i < clip->windows.size(); i++)
		{
			const FrameWindow& w = clip->windows[i].range;
			if (m.frame == w.from) bus.emit(MotionEvent{ e, m.motion, w.name, MotionPhase::ENTER });
			if (m.frame == w.to + 1)
			{
				bus.emit(MotionEvent{ e, m.motion, w.name, MotionPhase::EXIT });
				forget([&](const Strike& s) { return std::get<0>(s) == e && std::get<1>(s) == static_cast<int>(i); });
			}
		}
		if (m.frame > clip->frames)
		{
			bus.emit(MotionEvent{ e, m.motion, "", MotionPhase::END });
			m.motion.clear();
			m.frame = 0;
			return;
		}

		auto& anims = cm.getComponentArray<SpriteAnimationComponent>();
		if (!clip->clip.empty() && anims.hasComponent(e))
		{
			//コマの境目ちょうどの時刻は float の丸めで前のコマになることがある(60fps なら64フレーム目)ので、境目を少し過ぎた時刻を書く
			auto& anim = anims.getComponent(e);
			anim.clip = clip->clip;
			anim.time = (m.frame - 1 + 0.01f) / 60.0f;
			anim.playing = false;
		}

		for (auto& [index, box] : activeMotionBoxes(world, e))
		{
			const MotionWindow& w = clip->windows[index];
			for (Entity other : world.col().queryBox(world, box, opponents(w.tag), e).entities)
			{
				if (struck.insert({ e, index, other }).second) bus.emit(MotionHitEvent{ e, other, m.motion, w.range.name });
			}
		}
	}
};

GOMI_REGISTER
{
	components.add<MotionComponent>("Motion")
		.field("motions", &MotionComponent::motions)
		.runtime("motion", &MotionComponent::motion)
		.runtime("frame", &MotionComponent::frame)
		.field("flipX", &MotionComponent::flipX)
		.field("mirrorX", &MotionComponent::mirrorX)
		.runtime("paused", &MotionComponent::paused);
	systems.add<MotionSystem>("MotionSystem");
}
