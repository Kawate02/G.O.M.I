// モーションの試作のテスト。GomiGame.dll を読み、画面なしの World を1歩ずつ進めて確かめる。引数はプロジェクトのフォルダ
#include "AnimationClip.h"
#include "CollisionRule.h"
#include "ComponentRegistry.h"
#include "GameModule.h"
#include "Project.h"
#include "SceneLoader.h"
#include "SystemRegistry.h"
#include "World.h"

#include <cmath>
#include <iostream>
#include <memory>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::cerr << "FAIL line " << __LINE__ << ": " #cond << std::endl; failures++; } } while (0)
#define CHECK_EQ(a, b) do { auto va = (a); auto vb = (b); if (!(va == vb)) { std::cerr << "FAIL line " << __LINE__ << ": " #a " = " << Json(va).dump() << ", expected " << Json(vb).dump() << std::endl; failures++; } } while (0)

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
	/// key を押した状態で1歩進める(押した瞬間は前の歩で押していない時だけ)
	void step(std::initializer_list<InputKey> keys = {})
	{
		std::copy(std::begin(input.key), std::end(input.key), std::begin(input.deltakey));
		std::fill(std::begin(input.key), std::end(input.key), char(0));
		for (InputKey k : keys) input.key[static_cast<int>(k)] = 1;
		render.clear();
		world->update(1.0f / 60);
	}
	void steps(int n) { for (int i = 0; i < n; i++) step(); }
	Json of(const std::string& name)
	{
		for (auto& e : world->getEntities())
		{
			Json c = SceneLoader::componentsOf(*world, e);
			if (c.contains("Name") && c["Name"]["name"] == name) return c;
		}
		return Json();
	}
	int hits(const std::string& name) { return of(name)["TrialTarget"]["hits"].get<int>(); }
	Json hitFrames(const std::string& name) { return of(name)["TrialTarget"]["hitFrames"]; }
	int frame() { return of("player")["Motion"]["frame"].get<int>(); }
	/// 今出ている絵のコマ(シートの何列目か)
	int column() { return static_cast<int>(std::lround(of("player")["Renderer"]["uv"][0].get<float>() * 4)); }
};

/// 途中の状態を保存して別の World に作り直す(エディタの巻き戻しと同じ手順)。keepSystems が false なら System の状態だけ捨てる
static std::unique_ptr<Sim> rewind(Sim& from, bool keepSystems = true)
{
	std::vector<Entity> order;
	Json saved = SceneLoader::save(*from.world, &order);
	Json run = from.world->runState(order);
	if (!keepSystems) for (auto& s : run["systems"]) s = Json();
	auto to = std::make_unique<Sim>(saved);
	to->world->restoreRunState(run);
	return to;
}

int main(int argc, char** argv)
{
	if (argc < 2) return 2;
	registerBuiltinComponents();
	registerBuiltinSystems();
	Project::getInstance().open(argv[1]);
	loadCollisionSettings(Project::getInstance().read());
	GameModule module;
	std::string error;
	if (!module.load(Project::getInstance().buildDir() / "bin" / "GomiGame.dll", error)) { std::cerr << error << std::endl; return 1; }
	const Json scene = AssetDatabase::getInstance().readJson(SceneLoader::scenePath("Motion"));
	const InputKey J = InputKey::KEY_J, K = InputKey::KEY_K, A = InputKey::KEY_A;

	{ // 8フレーム目に1回だけ当たり、続く4フレームの間は同じ的に当たらない。絵は同じ歩に変わる
		Sim s(scene);
		s.steps(3);
		s.step({ J });
		CHECK_EQ(s.frame(), 1); // 押した歩に1フレーム目になる
		for (int f = 2; f <= 7; f++) { s.step(); CHECK_EQ(s.frame(), f); CHECK_EQ(s.hits("right"), 0); }
		s.step();
		CHECK_EQ(s.frame(), 8);
		CHECK_EQ(s.hits("right"), 1);
		for (int f = 9; f <= 32; f++) { s.step(); CHECK_EQ(s.hits("right"), 1); }
		CHECK_EQ(s.frame(), 32);
		CHECK_EQ(s.hitFrames("right"), Json::array({ 8 }));
		CHECK_EQ(s.hits("left"), 0);
		s.step();
		CHECK_EQ(s.of("player")["Motion"]["motion"], Json("")); // 33歩目に終わる
		CHECK_EQ(s.column(), 0);
	}
	{ // 絵: durations [1, 6, 4, 21](合わせて32)のコマの境目が、技のフレームと1つもずれない
		Sim s(scene);
		s.step({ J });
		for (int f = 1; f <= 32; f++)
		{
			CHECK_EQ(s.frame(), f);
			CHECK_EQ(s.column(), f <= 1 ? 0 : f <= 7 ? 1 : f <= 11 ? 2 : 3);
			s.step();
		}
	}
	{ // 途中へ巻き戻して流し直す(Entity の番号をずらしておく): どのフレームからでも最後まで同じ
		for (int at = 1; at <= 14; at++)
		{
			Json withExtra = scene;
			withExtra["entities"].insert(withExtra["entities"].begin(), Json::parse(R"({ "components": { "Name": { "name": "dead" } } })"));
			Sim s(withExtra);
			s.world->destroyEntity(s.world->getEntities()[0]);
			s.step({ J });
			while (s.frame() < at && s.frame() > 0) s.step();
			auto r = rewind(s);
			for (int i = 0; i < 40; i++)
			{
				s.step(); r->step();
				CHECK(SceneLoader::save(*s.world) == SceneLoader::save(*r->world));
			}
			CHECK_EQ(r->hitFrames("right"), Json::array({ 8 }));
		}
		// 当て済みの相手を戻さないと2回当たる(上のテストが見ている物が効いている証拠)
		Sim s(scene);
		s.step({ J });
		s.steps(8); // 9フレーム目
		auto r = rewind(s, false);
		r->steps(10);
		CHECK_EQ(r->hits("right"), 2);
	}
	{ // 同じ名前の区間が2つ: 2回当たる
		Sim s(scene);
		s.step({ K });
		s.steps(30);
		CHECK_EQ(s.hitFrames("right"), Json::array({ 8, 14 }));
	}
	{ // 向きを返す: 箱が反対側の的だけに当たる
		Sim s(scene);
		s.step({ A });
		s.step({ J });
		s.steps(30);
		CHECK_EQ(s.hitFrames("left"), Json::array({ 8 }));
		CHECK_EQ(s.hits("right"), 0);
	}
	{ // 止めている間はフレームも絵も進まず、当たりも増えない
		Json paused = scene;
		paused["entities"][0]["components"]["Motion"]["paused"] = true;
		Sim s(paused);
		s.step({ J });
		s.steps(3);
		CHECK_EQ(s.frame(), 0);
		CHECK_EQ(s.of("player")["Motion"]["motion"], Json("slash"));
		CHECK_EQ(s.hits("right"), 0);
	}
	{ // cancel の区間で出し直す: 頭から流れ、もう一度当たる
		Sim s(scene);
		s.step({ J });
		while (s.frame() < 21 && s.frame() > 0) s.step();
		s.step({ J }); // 21フレーム目の状態で押す = まだ区間の外
		CHECK_EQ(s.frame(), 22);
		s.step();
		s.step({ J });
		CHECK_EQ(s.frame(), 1);
		s.steps(10);
		CHECK_EQ(s.hitFrames("right"), Json::array({ 8, 8 }));
	}
	{ // 技が終わった歩の次の歩に押すと1フレーム目になる = 続けて出しても、何も流れない歩が必ず1回挟まる(設計書の形のまま)
		Sim s(scene);
		s.step({ K });
		s.steps(23);
		CHECK_EQ(s.frame(), 24);
		s.step({ J }); // 25歩目: 入力を見る時はまだ24フレーム目なので受け付けない。この歩で終わる
		CHECK_EQ(s.frame(), 0);
		s.step();
		s.step({ J });
		CHECK_EQ(s.frame(), 1);
	}
	{ // 測る: SpriteAnimation.time を (frame-1)/60 で書くと、fps ごとに整数の計算とずれるフレームがあるか。(frame-0.5)/60 ならどうか
		for (int fps : { 6, 8, 10, 12, 15, 20, 24, 30, 60 })
		{
			AnimationClip clip;
			clip.fps = static_cast<float>(fps);
			clip.loop = false;
			clip.frames.resize(600);
			clip.durations.assign(600, 1.0f);
			int head = 0, middle = 0, nudged = 0, first = 0;
			for (int f = 1; f <= 600; f++)
			{
				int expected = (f - 1) * fps / 60;
				if (clip.frameAt((f - 1) / 60.0f) != expected) { head++; if (!first) first = f; }
				if (clip.frameAt((f - 0.5f) / 60.0f) != expected) middle++;
				if (clip.frameAt((f - 1 + 0.01f) / 60.0f) != expected) nudged++;
			}
			std::cout << "fps " << fps << ": (frame-1)/60 off " << head << "/600" << (first ? " first at frame " + std::to_string(first) : "") << ", (frame-0.5)/60 off " << middle << "/600, (frame-1+0.01)/60 off " << nudged << "/600" << std::endl;
			CHECK_EQ(nudged, 0); // MotionSystem が使っている書き方
		}
	}
	std::cout << (failures ? "MotionTrialTest: FAILED " + std::to_string(failures) : std::string("MotionTrialTest: all passed")) << std::endl;
	return failures ? 1 : 0;
}
