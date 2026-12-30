#include "Motion.h"

#include <algorithm>
#include <memory>
#include <set>
#include <tuple>

namespace
{
	int readInt(const Json& json, const char* key, const std::string& source)
	{
		if (!json.contains(key) || !json[key].is_number_integer()) throw std::runtime_error(source + ": \"" + key + "\" must be an integer");
		return json[key].get<int>();
	}

	void onlyKeys(const Json& json, const std::set<std::string>& known, const std::string& source)
	{
		if (!json.is_object()) throw std::runtime_error(source + ": expected an object");
		for (auto& [key, v] : json.items()) if (!known.count(key)) throw std::runtime_error(source + ": unknown key \"" + key + "\"");
	}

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

	/// <summary>
	/// 仮: CollisionContext::queryBox の代わり。グリッドを使わず全部を見る(エンジンに入れる時は queryAt の中の調べる所と共有する)。Entity の番号順で返す
	/// </summary>
	std::vector<Entity> queryBox(World& world, const Box& box, TagSet otherTag, Entity ignore)
	{
		std::vector<Entity> hit;
		auto& cm = world.getComponentManager();
		cm.each<CollisionComponent, TransformComponent, EntityTagComponent>([&](Entity e) {
			if (!world.alive(e) || e == ignore || !cm.getComponentArray<EntityTagComponent>().getComponent(e).has(otherTag)) return;
			auto& col = cm.getComponentArray<CollisionComponent>().getComponent(e);
			Vec3 min = cm.getComponentArray<TransformComponent>().getComponent(e).position + col.offset;
			bool touching = col.type == CollisionType::BOX ? CollisionContext::checkAABB(box, { min, min + col.size }) : CollisionContext::checkSphereAABB({ min, col.radius }, box);
			if (touching) hit.push_back(e);
			});
		std::sort(hit.begin(), hit.end());
		return hit;
	}
}

MotionClip MotionClip::parse(const Json& json, const std::string& source)
{
	onlyKeys(json, { "frames", "clip", "windows" }, source);
	MotionClip motion;
	motion.frames = readInt(json, "frames", source);
	if (motion.frames < 1) throw std::runtime_error(source + ": \"frames\" must be 1 or more");
	if (json.contains("clip")) motion.clip = json["clip"].get<std::string>();
	for (auto& w : json.value("windows", Json::array()))
	{
		const std::string where = source + ": windows[" + std::to_string(motion.windows.size()) + "]";
		onlyKeys(w, { "name", "from", "to", "box", "tag" }, where);
		MotionWindow window;
		window.range = { w.at("name").get<std::string>(), readInt(w, "from", where), readInt(w, "to", where) };
		if (window.range.from < 1 || window.range.from > window.range.to || window.range.to > motion.frames) throw std::runtime_error(where + ": 1 <= from <= to <= frames");
		if (w.contains("box") != w.contains("tag")) throw std::runtime_error(where + ": write \"box\" and \"tag\" together");
		if (w.contains("box"))
		{
			window.hasBox = true;
			window.box = w["box"].get<std::array<float, 4>>();
			window.tag = TagSet::of(w["tag"].get<std::string>());
		}
		motion.windows.push_back(std::move(window));
	}
	return motion;
}

const MotionClip* MotionClip::load(const AssetID& path)
{
	//仮: 読んだら DLL を外すまで覚えたまま(エディタで JSON を直した時の読み直しは無い)
	static std::map<AssetID, std::unique_ptr<MotionClip>> cache;
	auto it = cache.find(path);
	if (it != cache.end()) return it->second.get();
	std::unique_ptr<MotionClip> motion;
	try { motion = std::make_unique<MotionClip>(parse(AssetDatabase::getInstance().readJson(path), path)); }
	catch (const std::exception& e) { AssetDatabase::getInstance().warnOnce("motion:" + path, std::string("motion error (") + e.what() + ")"); }
	return (cache[path] = std::move(motion)).get();
}

MotionBus& MotionBus::get()
{
	static MotionBus bus;
	return bus;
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
		if (!w.hasBox || !inFrameWindow(w.range, m->frame)) continue;
		//x を返す: 軸 mirrorX から同じだけ反対側へ
		float x = m->flipX ? 2 * m->mirrorX - w.box[0] - w.box[2] : w.box[0];
		Vec3 min(pos.x + x, pos.y + w.box[1], pos.z);
		result.push_back({ static_cast<int>(i), Box{ min, min + Vec3(w.box[2], w.box[3], 0) } });
	}
	return result;
}

/// <summary>
/// 技のフレームを1歩に1つ進め、区間の出入りと当たりを MotionBus に出す。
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
		auto& bus = MotionBus::get();
		bus.motions.clear();
		bus.hits.clear();
		auto& cm = world.getComponentManager();
		std::vector<Entity> entities;
		cm.each<MotionComponent, TransformComponent>([&](Entity e) { if (world.alive(e)) entities.push_back(e); });
		std::sort(entities.begin(), entities.end());
		for (Entity e : entities) advance(world, e);
	}

private:
	void advance(World& world, Entity e)
	{
		auto& bus = MotionBus::get();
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
			bus.motions.push_back({ e, m.motion, "", MotionPhase::START });
		}
		for (size_t i = 0; i < clip->windows.size(); i++)
		{
			const FrameWindow& w = clip->windows[i].range;
			if (m.frame == w.from) bus.motions.push_back({ e, m.motion, w.name, MotionPhase::ENTER });
			if (m.frame == w.to + 1)
			{
				bus.motions.push_back({ e, m.motion, w.name, MotionPhase::EXIT });
				forget([&](const Strike& s) { return std::get<0>(s) == e && std::get<1>(s) == static_cast<int>(i); });
			}
		}
		if (m.frame > clip->frames)
		{
			bus.motions.push_back({ e, m.motion, "", MotionPhase::END });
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
			for (Entity other : queryBox(world, box, opponents(w.tag), e))
			{
				if (struck.insert({ e, index, other }).second) bus.hits.push_back({ e, other, m.motion, w.range.name });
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
