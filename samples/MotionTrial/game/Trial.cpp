// 試作を動かす側(ゲームのコードに当たる): J で slash、K で double(2段)、A・D で向き。
// 技の数字は assets/motions/ にあり、ここには「いつ出すか」「当たったら何をするか」だけを書く
// 技を進めるのはエンジンの MotionSystem。
#include "GameCode.h"
#include "MotionClip.h"
#include "MotionSystem.h"
#include "SpriteAnimationSystem.h"

#include <string>
#include <vector>

/// 今のフレームで出ている箱(向きを返した後)。見えるように描くためだけに、エンジンと同じ計算をする
static std::vector<Box> activeMotionBoxes(World& world, Entity entity)
{
	std::vector<Box> result;
	auto& cm = world.getComponentManager();
	const auto& m = cm.getComponentArray<MotionComponent>().getComponent(entity);
	auto it = m.motions.find(m.motion);
	const MotionClip* clip = it == m.motions.end() ? nullptr : MotionClip::load(it->second);
	if (!clip) return result;
	const Vec3 pos = cm.getComponentArray<TransformComponent>().getComponent(entity).position;
	for (auto& w : clip->windows)
	{
		if (!w.box || !inFrameWindow(w.range, m.frame)) continue;
		const auto& b = *w.box;
		Vec3 min(pos.x + (m.flipX ? 2 * m.mirrorX - b[0] - b[2] : b[0]), pos.y + b[1], pos.z);
		result.push_back({ min, min + Vec3(b[2], b[3], 0) });
	}
	return result;
}

struct TrialControlComponent
{
	int hold = 0; //0 より大きければ、hold 歩に1回だけ技のフレームを進める(録画で全フレームを1秒ずつ見せるため)
	int wait = 0;
};

struct TrialTargetComponent
{
	int hits = 0;
	std::vector<int> hitFrames; //当たった時の技のフレーム(テストと画面で見る)
	int flash = 0;
};

class TrialControlSystem : public ISystem
{
public:
	void initialize(World&) override {}
	void update(World& world, int, float) override
	{
		auto& cm = world.getComponentManager();
		auto& input = world.getInputState();
		cm.each<TrialControlComponent, MotionComponent, RendererComponent>([&](Entity e) {
			if (!world.alive(e)) return;
			auto& control = cm.getComponentArray<TrialControlComponent>().getComponent(e);
			auto& motion = cm.getComponentArray<MotionComponent>().getComponent(e);
			if (control.hold > 0)
			{
				control.wait = (control.wait + 1) % control.hold;
				motion.paused = control.wait != 0;
			}
			bool finished = isMotionFinished(world, e);
			bool left = input.isPressedKey(InputKey::KEY_A), right = input.isPressedKey(InputKey::KEY_D);
			if (finished && left != right)
			{
				//向きは絵と箱の2か所に書く(試作で手間を確かめる所)
				motion.flipX = left;
				cm.getComponentArray<RendererComponent>().getComponent(e).flipX = left;
			}
			if (!finished && !inMotionWindow(world, e, "cancel")) return;
			if (input.isDownKey(InputKey::KEY_J)) playMotion(world, e, "slash");
			else if (input.isDownKey(InputKey::KEY_K)) playMotion(world, e, "double");
			});
	}
};

class TrialHitSystem : public ISystem
{
public:
	void initialize(World&) override {}
	void update(World& world, int, float) override
	{
		auto& cm = world.getComponentManager();
		auto& motions = cm.getComponentArray<MotionComponent>();
		auto& targets = cm.getComponentArray<TrialTargetComponent>();
		for (auto& hit : world.event().motionHits())
		{
			if (!world.alive(hit.other) || !targets.hasComponent(hit.other)) continue;
			auto& target = targets.getComponent(hit.other);
			target.hits++;
			target.hitFrames.push_back(motions.getComponent(hit.self).frame);
			target.flash = 20;
		}
		for (auto& ev : world.event().motions())
		{
			if (ev.phase == MotionPhase::END) playAnimation(world, ev.self, "idle");
		}

		//ここから下は見えるようにするだけ
		auto text = [&](const std::string& s, float x, float y, int size) {
			world.getRenderQueue().addCommand({ TextRenderCommand{ s, { x, y }, size, Anchor::CENTER, { 10, 1, false } } });
		};
		cm.each<TrialTargetComponent, TransformComponent, RendererComponent>([&](Entity e) {
			if (!world.alive(e)) return;
			auto& target = targets.getComponent(e);
			auto& tf = cm.getComponentArray<TransformComponent>().getComponent(e);
			cm.getComponentArray<RendererComponent>().getComponent(e).flash = target.flash > 0 ? 1.0f : 0.0f;
			if (target.flash > 0) target.flash--;
			std::string s = "HITS " + std::to_string(target.hits);
			if (!target.hitFrames.empty()) s += "\nLAST AT " + std::to_string(target.hitFrames.back());
			text(s, tf.position.x + 24, 410, 20);
			});
		cm.each<MotionComponent>([&](Entity e) {
			if (!world.alive(e)) return;
			auto& m = motions.getComponent(e);
			std::string s = m.motion.empty() ? "IDLE" : m.motion + "  FRAME " + std::to_string(m.frame);
			for (const char* w : { "hit", "cancel" }) if (inMotionWindow(world, e, w)) s += std::string("  [") + w + "]";
			text(s, 400, 160, 28);
			for (auto& box : activeMotionBoxes(world, e))
			{
				world.getRenderQueue().addCommand({ SpriteRenderCommand{ .assetID = "images/hitbox.png", .position = { box.min.x, box.min.y },
					.scale = { (box.max.x - box.min.x) / 4, (box.max.y - box.min.y) / 4 }, .key = {.layer = 5, .order = 0, .useCamera = false } } });
			}
			});
		text("J: SLASH (hit 8-11)   K: DOUBLE (8-9, 14-15)   A/D: TURN", 400, 540, 18);
	}
};

GOMI_REGISTER
{
	components.add<TrialControlComponent>("TrialControl")
		.field("hold", &TrialControlComponent::hold)
		.runtime("wait", &TrialControlComponent::wait);
	components.add<TrialTargetComponent>("TrialTarget")
		.runtime("hits", &TrialTargetComponent::hits)
		.runtime("hitFrames", &TrialTargetComponent::hitFrames)
		.runtime("flash", &TrialTargetComponent::flash);
	systems.add<TrialControlSystem>("TrialControlSystem");
	systems.add<TrialHitSystem>("TrialHitSystem");
}
