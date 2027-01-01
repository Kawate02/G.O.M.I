// ゲームのコードの DLL(見本は tests/game_sample)を読み、登録・動作・外した後を確かめる。失敗したら行番号を出して 1 を返す
#include "GameModule.h"
#include "AssetDatabase.h"
#include "ComponentRegistry.h"
#include "SystemRegistry.h"
#include "ResourceRegistry.h"
#include "SceneLoader.h"
#include "World.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::cerr << "FAIL line " << __LINE__ << ": " #cond << std::endl; failures++; } } while (0)

struct Env
{
	InputState input;
	RenderQueue render;
	AudioQueue audio;
	ResourceStore resources;
};

struct TestItem
{
	std::string id;
	int count = 0;
};
GOMI_FIELDS(TestItem, id, count)

/// <summary>1周ごとに戻す側の見本</summary>
struct TestLoopState
{
	int hp = 10;
	float time = 0.5f;
	std::map<std::string, int> items;
	TestItem held;
};

/// <summary>戻さずに残す側の見本</summary>
struct TestKeepState
{
	int loops = 0;
	std::vector<std::string> log;
};

// Resource の個別リセット: 1つだけ戻す・間違いの時に変えない・持ったままの参照が生きている
static void testResourceReset()
{
	auto& registry = ResourceRegistry::getInstance();
	auto& db = AssetDatabase::getInstance();
	registry.add<TestLoopState>("TestLoopState")
		.field("hp", &TestLoopState::hp)
		.field("time", &TestLoopState::time)
		.field("items", &TestLoopState::items)
		.field("held", &TestLoopState::held);
	registry.add<TestKeepState>("TestKeepState")
		.field("loops", &TestKeepState::loops)
		.field("log", &TestKeepState::log);
	const auto previousRoot = db.getRoot();
	const auto folder = GameModule::exeDir() / "resource-reset-test";
	std::filesystem::create_directories(folder);
	db.setRoot(folder);
	const Json good = Json::parse(R"({
		"TestLoopState": { "hp": 7, "items": { "key": 1 }, "held": { "id": "sword", "count": 1 } },
		"TestKeepState": { "loops": 1 }
	})");
	const Json initialLoop = Json::parse(R"({ "hp": 7, "time": 0.5, "items": { "key": 1 }, "held": { "id": "sword", "count": 1 } })");
	const Json initialKeep = Json::parse(R"({ "loops": 1, "log": [] })");
	db.writeJson(ResourceStore::INITIAL_FILE, good);
	{
		ResourceStore resources;
		resources.resetToInitial();
		auto& loop = resources.get<TestLoopState>();
		auto& keep = resources.get<TestKeepState>();
		auto play = [&] {
			loop.hp = 2;
			loop.time = 9.0f;
			loop.items = { { "key", 5 }, { "gem", 3 } };
			loop.held = { "stick", 4 };
			keep.loops = 6;
			keep.log = { "a", "b" };
		};
		auto sameObjects = [&] { return &resources.get<TestLoopState>() == &loop && &resources.get<TestKeepState>() == &keep; };
		auto messageOf = [](auto&& call) {
			try { call(); }
			catch (const std::exception& ex) { return std::string(ex.what()); }
			return std::string();
		};

		// 1つだけ戻す: その型は resources.json の値(書いていない項目は既定値)、他の型はそのまま。持ったままの参照に見える
		play();
		const Json played = resources.save();
		resources.resetToInitial<TestLoopState>();
		CHECK(sameObjects());
		CHECK(loop.hp == 7 && loop.time == 0.5f && loop.items.size() == 1 && loop.held.id == "sword");
		CHECK(resources.save()["TestLoopState"] == initialLoop);
		CHECK(resources.save()["TestKeepState"] == played["TestKeepState"]);
		play();
		resources.resetToInitial("TestKeepState");
		CHECK(sameObjects());
		CHECK(resources.save()["TestKeepState"] == initialKeep);
		CHECK(resources.save()["TestLoopState"] == played["TestLoopState"]);

		// 全部を戻す口も、持ったままの参照が生きている
		play();
		resources.resetToInitial();
		CHECK(sameObjects() && loop.hp == 7 && keep.loops == 1);
		play();
		resources.reset(Json::parse(R"({ "TestKeepState": { "loops": 3 } })"));
		CHECK(sameObjects() && loop.hp == 10 && loop.items.empty() && keep.loops == 3 && keep.log.empty());

		// 初期値に saved の合う項目だけ重ねる。合わない項目は途中まで読めても初期値のまま
		play();
		resources.resetToInitialWith(Json::parse(R"({
			"TestLoopState": { "hp": "many", "time": 2.5, "items": { "gem": 2, "key": "x" }, "held": { "count": 8, "id": 5 }, "gone": 1 },
			"TestKeepState": { "log": ["a", 1] },
			"GoneState": { "x": 1 }
		})"));
		CHECK(sameObjects());
		CHECK(loop.time == 2.5f);
		loop.time = 0.5f;
		CHECK(resources.save()["TestLoopState"] == initialLoop);
		CHECK(resources.save()["TestKeepState"] == initialKeep);
		play();
		resources.resetToInitialWith(played);
		CHECK(sameObjects() && resources.save() == played);
		resources.resetToInitialWith(Json::parse(R"({ "TestLoopState": 3, "TestKeepState": { "loops": 4 } })"));
		CHECK(resources.save()["TestLoopState"] == initialLoop && keep.loops == 4);
		resources.resetToInitialWith(Json());
		CHECK(resources.save()["TestKeepState"] == initialKeep);

		// 知らない名前・登録していない型
		play();
		CHECK(messageOf([&] { resources.resetToInitial("Nope"); }).find("resources.json: unknown resource \"Nope\"") == 0);
		struct NotRegistered { int v = 0; };
		CHECK(messageOf([&] { resources.resetToInitial<NotRegistered>(); }).find("is not registered") != std::string::npos);
		CHECK(resources.save() == played);

		// resources.json の間違い(戻す型の中・他の型の中・JSON として読めない)は、ファイル名付きの例外で値は変わらない
		for (const char* text : { R"({ "TestLoopState": { "time": 1, "hp": "bad" } })", R"({ "TestKeepState": { "loop": 1 } })", R"({ "TestLoopState": )" })
		{
			{ std::ofstream(db.resolve(ResourceStore::INITIAL_FILE)) << text; }
			CHECK(messageOf([&] { resources.resetToInitial<TestLoopState>(); }).find("resources.json: ") == 0);
			CHECK(messageOf([&] { resources.resetToInitial(); }).find("resources.json: ") == 0);
			CHECK(messageOf([&] { resources.resetToInitialWith(Json::object()); }).find("resources.json: ") == 0);
			CHECK(sameObjects() && resources.save() == played);
		}

		// resources.json が無ければ型の既定値
		std::filesystem::remove(db.resolve(ResourceStore::INITIAL_FILE));
		resources.resetToInitial<TestLoopState>();
		CHECK(loop.hp == 10 && loop.items.empty() && keep.loops == 6);
	}
	registry.truncate(0);
	std::filesystem::remove_all(folder);
	if (!previousRoot.empty()) db.setRoot(previousRoot);
}

/// <summary>後から足した Resource の見本(全部の項目が omitDefault)</summary>
struct TestRunState
{
	int loops = 0;
	int lives = 3;
	std::vector<std::string> log;
};

/// <summary>omitDefault の項目と、付いていない項目が混ざった型</summary>
struct TestMixedState
{
	int always = 1;
	int added = 2;
};

// 確認点の状態の JSON: omitDefault の項目は resources.json の初期値のままなら書かない。save() はいつも全部書く
static void testSaveForCheckpoint()
{
	auto& registry = ResourceRegistry::getInstance();
	auto& db = AssetDatabase::getInstance();
	registry.add<TestKeepState>("TestKeepState")
		.field("loops", &TestKeepState::loops)
		.field("log", &TestKeepState::log);
	registry.add<TestRunState>("TestRunState")
		.field("loops", &TestRunState::loops).omitDefault()
		.field("lives", &TestRunState::lives).omitDefault()
		.field("log", &TestRunState::log).omitDefault();
	registry.add<TestMixedState>("TestMixedState")
		.field("always", &TestMixedState::always)
		.field("added", &TestMixedState::added).omitDefault();
	const auto previousRoot = db.getRoot();
	const auto folder = GameModule::exeDir() / "resource-checkpoint-test";
	std::filesystem::create_directories(folder);
	db.setRoot(folder);
	// lives は型の既定値(3)と違う初期値
	db.writeJson(ResourceStore::INITIAL_FILE, Json::parse(R"({ "TestRunState": { "lives": 5 } })"));
	{
		ResourceStore resources;
		resources.resetToInitial();
		auto& run = resources.get<TestRunState>();
		auto& keep = resources.get<TestKeepState>();
		auto& mixed = resources.get<TestMixedState>();

		// 初期値のまま: 型ごと書かない。付いていない項目はいつも書く
		const Json initial = resources.save();
		CHECK(initial["TestRunState"] == Json::parse(R"({ "loops": 0, "lives": 5, "log": [] })"));
		CHECK(initial["TestMixedState"] == Json::parse(R"({ "always": 1, "added": 2 })"));
		CHECK(resources.saveForCheckpoint() == Json::parse(R"({ "TestKeepState": { "loops": 0, "log": [] }, "TestMixedState": { "always": 1 } })"));

		// 1項目を変える: その項目だけ出る。save() は全項目
		run.loops = 2;
		CHECK(resources.saveForCheckpoint()["TestRunState"] == Json::parse(R"({ "loops": 2 })"));
		CHECK(resources.save()["TestRunState"] == Json::parse(R"({ "loops": 2, "lives": 5, "log": [] })"));
		run.loops = 0;
		run.log = { "a" };
		CHECK(resources.saveForCheckpoint()["TestRunState"] == Json::parse(R"({ "log": ["a"] })"));
		run.log.clear();
		mixed.added = 4;
		CHECK(resources.saveForCheckpoint()["TestMixedState"] == Json::parse(R"({ "always": 1, "added": 4 })"));
		mixed.added = 2;

		// 比べる相手は resources.json の初期値。型の既定値と同じでも、初期値と違えば出る
		run.lives = 3;
		CHECK(resources.saveForCheckpoint()["TestRunState"] == Json::parse(R"({ "lives": 3 })"));
		run.lives = 5;
		CHECK(!resources.saveForCheckpoint().contains("TestRunState"));

		// 付いていない項目だけの型は save() と同じ
		CHECK(resources.saveForCheckpoint()["TestKeepState"] == resources.save()["TestKeepState"]);
		keep.loops = 6;
		keep.log = { "b" };
		CHECK(resources.saveForCheckpoint()["TestKeepState"] == resources.save()["TestKeepState"]);

		// 呼んでも値も参照も変わらない
		CHECK(&resources.get<TestRunState>() == &run && run.lives == 5 && keep.loops == 6);

		// resources.json が読めない時は全部書く
		for (const char* text : { R"({ "TestRunState": { "lives": "bad" } })", R"({ "Nope": {} })", R"({ "TestRunState": )" })
		{
			{ std::ofstream(db.resolve(ResourceStore::INITIAL_FILE)) << text; }
			CHECK(resources.saveForCheckpoint() == resources.save());
		}
		// 無ければ型の既定値と比べる
		std::filesystem::remove(db.resolve(ResourceStore::INITIAL_FILE));
		CHECK(resources.saveForCheckpoint()["TestRunState"] == Json::parse(R"({ "lives": 5 })"));
	}
	registry.truncate(0);
	std::filesystem::remove_all(folder);
	if (!previousRoot.empty()) db.setRoot(previousRoot);
}

static int hpOf(World& world)
{
	return SceneLoader::componentsOf(world, world.getEntities()[0])["SampleHp"]["hp"].get<int>();
}

int main()
{
	registerBuiltinComponents();
	registerBuiltinSystems();
	auto& components = ComponentRegistry::getInstance();
	auto& systems = SystemRegistry::getInstance();
	const size_t builtinComponents = components.size();
	const size_t builtinSystems = systems.size();
	const auto dll = GameModule::exeDir() / "GameSampleModule.dll";
	const Json scene = Json::parse(R"({
		"systems": ["SampleDamageSystem"],
		"entities": [ { "components": { "SampleHp": { "hp": 5 } } } ]
	})");

	for (int round = 0; round < 2; round++) // 外して読み直しても同じに動く
	{
		GameModule module;
		std::string error;
		CHECK(module.load(dll, error));
		if (!error.empty()) std::cerr << "  " << error << std::endl;
		CHECK(components.find("SampleHp") != nullptr);
		CHECK(systems.contains("SampleDamageSystem"));
		CHECK(ResourceRegistry::getInstance().find("SampleScore") != nullptr);
		{
			Env env;
			auto world = std::make_unique<World>(env.input, env.render, env.audio, env.resources);
			world->initialize(scene, "test");
			CHECK(hpOf(*world) == 5);
			world->update(1.0f / 60);
			world->update(1.0f / 60);
			CHECK(hpOf(*world) == 3);
			// Resource は World を作り直しても残る
			CHECK(env.resources.save()["SampleScore"]["hits"] == 2);
			world->release();
			world = std::make_unique<World>(env.input, env.render, env.audio, env.resources);
			world->initialize(scene, "test");
			world->update(1.0f / 60);
			CHECK(env.resources.save()["SampleScore"]["hits"] == 3);
			// 初期値の上書き: 書いた項目だけ、知らない名前・項目は名前付きの例外で値は変わらない
			env.resources.reset(Json::parse(R"({ "SampleScore": { "log": ["a"] } })"));
			CHECK(env.resources.save()["SampleScore"] == Json::parse(R"({ "hits": 0, "log": ["a"] })"));
			std::string message;
			try { env.resources.reset(Json::parse(R"({ "SampleScore": { "hit": 1 } })"), "resources.json"); }
			catch (const std::exception& ex) { message = ex.what(); }
			CHECK(message.find("resources.json: SampleScore: unknown field \"hit\"") != std::string::npos);
			message.clear();
			try { env.resources.reset(Json::parse(R"({ "Score": {} })"), "resources.json"); }
			catch (const std::exception& ex) { message = ex.what(); }
			CHECK(message.find("resources.json: unknown resource \"Score\"") != std::string::npos);
			CHECK(env.resources.save()["SampleScore"]["log"] == Json::parse(R"(["a"])"));
			env.resources.clear();
		} // World(DLL の型の配列と System)と Resource の値を先に消す
		module.unload();
		CHECK(ResourceRegistry::getInstance().size() == 0);
		CHECK(components.size() == builtinComponents);
		CHECK(systems.size() == builtinSystems);
		CHECK(components.find("SampleHp") == nullptr);
	}

	testResourceReset();
	testSaveForCheckpoint();

	// 組み込みと同じ名前は登録できない
	CHECK(components.find("Transform") != nullptr);
	bool threw = false;
	struct Dummy { int v = 0; };
	try { components.add<Dummy>("Transform"); }
	catch (const std::exception&) { threw = true; }
	CHECK(threw);
	CHECK(components.size() == builtinComponents);

	// 無い DLL は理由付きで失敗する
	GameModule missing;
	std::string error;
	CHECK(!missing.load(GameModule::exeDir() / "NoSuchGame.dll", error));
	CHECK(!error.empty());

	if (failures == 0) std::cout << "GameModuleTest: OK" << std::endl;
	return failures == 0 ? 0 : 1;
}
