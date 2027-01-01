// 見本のボス戦(samples/Demo の Boss シーンと game/BossFightSystem.cpp)のテスト。GomiGame.dll を読み、画面なしの World を1歩ずつ進める。
// 技の数字(assets/motions/)は試遊で変わるので、区間のフレームは JSON から読んで使う。失敗したら行番号を出して 1 を返す
#include "CollisionRule.h"
#include "ComponentRegistry.h"
#include "GameModule.h"
#include "MotionClip.h"
#include "Project.h"
#include "SceneLoader.h"
#include "SystemRegistry.h"
#include "World.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::cerr << "FAIL line " << __LINE__ << ": " #cond << std::endl; failures++; } } while (0)
#define CHECK_EQ(a, b) do { auto va = (a); auto vb = (b); if (!(va == vb)) { std::cerr << "FAIL line " << __LINE__ << ": " #a " = " << Json(va).dump() << ", expected " << Json(vb).dump() << std::endl; failures++; } } while (0)

static const InputKey ATTACK = InputKey::KEY_J, DODGE = InputKey::KEY_K, PARRY = InputKey::KEY_L;
static const InputKey LEFT = InputKey::KEY_A, RIGHT = InputKey::KEY_D;

struct Sim
{
	InputState input;
	RenderQueue render;
	AudioQueue audio;
	ResourceStore resources;
	std::unique_ptr<World> world;

	explicit Sim(const Json& scene)
	{
		world = std::make_unique<World>(input, render, audio, resources);
		world->initialize(scene, "test");
	}
	~Sim() { world->release(); }
	/// keys を押した状態で1歩進める(押した瞬間は前の歩で押していない時だけ)
	void step(std::initializer_list<InputKey> keys = {})
	{
		std::copy(std::begin(input.key), std::end(input.key), std::begin(input.deltakey));
		std::fill(std::begin(input.key), std::end(input.key), char(0));
		for (InputKey k : keys) input.key[static_cast<int>(k)] = 1;
		render.clear();
		world->update(1.0f / 60);
	}
	void steps(int n) { for (int i = 0; i < n; i++) step(); }
	/// 技のフレームが f になるまで進める
	void until(int f) { for (int i = 0; i < 200 && frame() != f; i++) step(); CHECK_EQ(frame(), f); }
	Json of(const std::string& name)
	{
		for (auto& e : world->getEntities())
		{
			Json c = SceneLoader::componentsOf(*world, e);
			if (c.contains("Name") && c["Name"]["name"] == name) return c;
		}
		return Json();
	}
	int hp() { return of("boss")["Boss"]["hp"].get<int>(); }
	int frame() { return of("player")["Motion"]["frame"].get<int>(); }
	std::string motion() { return of("player")["Motion"]["motion"].get<std::string>(); }
	float x() { return of("player")["Transform"]["position"][0].get<float>(); }
};

static const MotionClip& clip(const std::string& name) { return *MotionClip::load("motions/" + name + ".json"); }

static FrameWindow windowOf(const std::string& motion, const std::string& window)
{
	for (auto& w : clip(motion).windows) if (w.range.name == window) return w.range;
	std::cerr << "FAIL: " << motion << " has no window " << window << std::endl;
	failures++;
	return {};
}

/// 自機を、攻撃の箱が右向きでボスに届く所(reach が false なら届かない所)に置いたシーン
static Json placed(Json scene, bool reach)
{
	float boss = 0;
	for (auto& e : scene["entities"]) if (e["components"]["Name"]["name"] == "boss") boss = e["components"]["Transform"]["position"][0].get<float>();
	float box = 0, width = 0;
	for (auto& w : clip("attack").windows) if (w.box) { box = (*w.box)[0]; width = (*w.box)[2]; }
	for (auto& e : scene["entities"]) if (e["components"]["Name"]["name"] == "player")
		e["components"]["Transform"]["position"][0] = boss - box - width + (reach ? width / 2 : -10);
	return scene;
}

int main()
{
	registerBuiltinComponents();
	registerBuiltinSystems();
	Project::getInstance().open(GOMI_DEMO_DIR);
	loadCollisionSettings(Project::getInstance().read());
	GameModule module;
	std::string error;
	if (!module.load(Project::getInstance().buildDir() / "bin" / "GomiGame.dll", error)) { std::cerr << error << std::endl; return 1; }
	try
	{
		const Json scene = AssetDatabase::getInstance().readJson(SceneLoader::scenePath("Boss"));
		const Json near = placed(scene, true), far = placed(scene, false);
		const int cancelFrom = windowOf("attack", "cancel").from;
		const int hitFrom = windowOf("attack", "hit").from;

		// 検証: 攻撃の cancel の区間より前に攻撃を押す → 新しい技は出ない(どのフレームで押しても。回避・受け流しも同じ)
		for (InputKey key : { ATTACK, DODGE, PARRY }) for (int at = 1; at < cancelFrom; at++)
		{
			Sim s(near);
			s.step({ ATTACK });
			CHECK_EQ(s.frame(), 1); //押した歩に1フレーム目になる
			if (at == 1) s.step(); //同じキーを続けて押した事にしない
			while (s.frame() < at) s.step();
			const int before = s.frame();
			s.step({ key });
			CHECK_EQ(s.motion(), std::string("attack"));
			CHECK_EQ(s.frame(), before + 1);
		}
		// cancel の区間に入ったら、3つとも出し直せる
		for (auto& [key, name] : { std::pair<InputKey, std::string>{ ATTACK, "attack" }, { DODGE, "dodge" }, { PARRY, "parry" } })
		{
			Sim s(near);
			s.step({ ATTACK });
			s.until(cancelFrom);
			s.step({ key });
			CHECK_EQ(s.motion(), name);
			CHECK_EQ(s.frame(), 1);
		}

		{ // 検証: 攻撃の hit の区間で的に重なる → 的の HP が1回ぶんだけ減る
			Sim s(near);
			const int hp = s.hp();
			const int damage = s.of("player")["Fighter"]["attackDamage"].get<int>();
			CHECK(damage > 0);
			s.step({ ATTACK });
			s.until(hitFrom - 1);
			CHECK_EQ(s.hp(), hp);
			s.step();
			CHECK_EQ(s.hp(), hp - damage);
			while (!s.motion().empty()) { s.step(); CHECK_EQ(s.hp(), hp - damage); }
			s.step({ ATTACK }); //もう一度振れば、もう1回ぶん減る
			s.steps(clip("attack").frames);
			CHECK_EQ(s.hp(), hp - 2 * damage);
		}
		{ // 届かない所・反対向き・回避・受け流しでは減らない
			Sim s(far);
			const int hp = s.hp();
			s.step({ ATTACK });
			s.steps(clip("attack").frames + 1);
			CHECK_EQ(s.hp(), hp);
			Sim back(near);
			back.step({ LEFT });
			back.step({ ATTACK });
			back.steps(clip("attack").frames + 1);
			CHECK_EQ(back.hp(), hp);
			for (InputKey key : { DODGE, PARRY })
			{
				Sim other(near);
				other.step({ key });
				other.steps(40);
				CHECK_EQ(other.hp(), hp);
			}
		}
		{ // HP は 0 より下にならない
			Json weak = near;
			for (auto& e : weak["entities"]) if (e["components"]["Name"]["name"] == "boss") e["components"]["Boss"]["hp"] = 1;
			for (auto& e : weak["entities"]) if (e["components"]["Name"]["name"] == "player") e["components"]["Fighter"]["attackDamage"] = 5;
			Sim s(weak);
			s.step({ ATTACK });
			s.steps(clip("attack").frames);
			CHECK_EQ(s.hp(), 0);
		}
		{ // 回避は向いている側へ move の区間の分だけ進み、受け流しは動かない。技の間は歩けない
			const FrameWindow move = windowOf("dodge", "move");
			windowOf("dodge", "evade");
			windowOf("parry", "parry");
			Sim s(scene);
			const float speed = s.of("player")["Fighter"]["dodgeSpeed"].get<float>();
			const float length = speed / 60 * (move.to - move.from + 1);
			const float start = s.x();
			s.step({ DODGE });
			for (int i = 0; i < clip("dodge").frames; i++) s.step({ LEFT });
			CHECK(std::abs(s.x() - (start + length)) < 0.01f);
			Sim left(scene);
			left.step({ LEFT, DODGE }); //向きと同時に押す
			left.steps(clip("dodge").frames);
			CHECK(std::abs(left.x() - (start - length)) < 0.01f);
			Sim parry(scene);
			parry.step({ PARRY });
			for (int i = 0; i < clip("parry").frames; i++) parry.step({ RIGHT });
			CHECK_EQ(parry.x(), start);
		}
		{ // 歩く。画面の端で止まる
			Sim s(scene);
			const float start = s.x();
			s.step({ RIGHT });
			CHECK(s.x() > start);
			for (int i = 0; i < 400; i++) s.step({ RIGHT });
			CHECK_EQ(s.x(), s.of("player")["Fighter"]["maxX"].get<float>());
			for (int i = 0; i < 400; i++) s.step({ LEFT });
			CHECK_EQ(s.x(), s.of("player")["Fighter"]["minX"].get<float>());
		}
	}
	catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << std::endl; failures++; }
	if (failures == 0) std::cout << "BossSampleTest: OK" << std::endl;
	return failures ? 1 : 0;
}
