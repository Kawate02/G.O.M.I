// エディタの中身(SceneEditor)のテスト。失敗したら行番号を出して 1 を返す
#include "Project.h"
#include "SceneEditor.h"
#include "ComponentRegistry.h"
#include "SystemRegistry.h"
#include "ResourceRegistry.h"
#include "SaveData.h"
#include "AnimationClip.h"
#include "FixedStep.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>

struct TestStatus
{
	int hp = 10;
};

/// <summary>initialize で Resource とセーブを変えるゲームのつもり(巻き戻しでも World を作り直すので動く)</summary>
class TestInitializeSystem : public ISystem
{
public:
	void initialize(World& world) override
	{
		world.resource<TestStatus>().hp = 77;
		SaveData::getInstance().save(world.getResources());
	}
	void update(World&, int, float) override {}
};

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::cerr << "FAIL line " << __LINE__ << ": " #cond << std::endl; failures++; } } while (0)

int main()
{
	registerBuiltinComponents();
	registerBuiltinSystems();
	auto& db = AssetDatabase::getInstance();
	Project::getInstance().open(Project::findRoot(""));
	std::string tmp = (std::filesystem::temp_directory_path() / "gomi_editor_test.json").generic_string();

	InputState input;
	RenderQueue render;
	AudioQueue audio;
	SceneEditor editor(input, render, audio);
	std::string error;

	// 新しいシーンはカメラと光の2つ
	CHECK(editor.entities().size() == 2);
	CHECK(editor.displayName(editor.entities()[0]) == "Camera");
	CHECK(!editor.isDirty() && !editor.canUndo());

	// 開く・名前
	CHECK(editor.open("Field", error));
	CHECK(editor.getPath() == "scenes/Field.json");
	CHECK(editor.entities().size() == 5);
	CHECK(editor.displayName(editor.entities()[0]) == "player");
	CHECK(editor.displayName(editor.entities()[2]) == "background [1]"); // 仲間が複数のプレハブは [番号]
	CHECK(!editor.open("NoSuchScene", error) && editor.getPath() == "scenes/Field.json");

	// 項目を変える → 元に戻す → やり直す
	Entity player = editor.entities()[0];
	editor.recordUndo();
	CHECK(editor.setField(player, "Transform", "position", Json::parse("[1, 2, 3]")));
	CHECK(editor.getField(player, "Transform", "position") == Json::parse("[1.0, 2.0, 3.0]"));
	CHECK(editor.isDirty() && editor.canUndo());
	CHECK(!editor.setField(player, "Transform", "position", Json::parse("\"bad\""), &error));
	editor.undo();
	player = editor.entities()[0];
	CHECK(editor.getField(player, "Transform", "position") == Json::parse("[100.0, 300.0, 0.0]"));
	CHECK(editor.canRedo());
	editor.redo();
	player = editor.entities()[0];
	CHECK(editor.getField(player, "Transform", "position") == Json::parse("[1.0, 2.0, 3.0]"));

	// プレハブの値と、プレハブに戻す
	CHECK(editor.prefabField(player, "Transform", "position") == Json::parse("[0.0, 0.0, 0.0]"));
	CHECK(editor.prefabField(player, "Move", "maxSpeed") == Json(400.0));
	editor.recordUndo();
	editor.setField(player, "Move", "maxSpeed", 999);
	CHECK(editor.revertToPrefab(player, "Move", "maxSpeed"));
	player = editor.entities()[0];
	CHECK(editor.getField(player, "Move", "maxSpeed") == Json(400.0));
	editor.undo(); // 戻す前(999)に戻る
	player = editor.entities()[0];
	CHECK(editor.getField(player, "Move", "maxSpeed") == Json(999.0));
	editor.redo();
	player = editor.entities()[0];
	CHECK(!editor.revertToPrefab(player, "Name", "name")); // プレハブに無いコンポーネント

	// コンポーネントの付け外し
	CHECK(editor.addComponent(player, "Name"));
	CHECK(!editor.addComponent(player, "Name")); // 二重には付かない
	editor.recordUndo();
	editor.setField(player, "Name", "name", "hero");
	CHECK(editor.displayName(player) == "hero");
	editor.removeComponent(player, "Physics");
	CHECK(editor.getField(player, "Physics", "gravity").is_null());

	// Entity の追加・複製・削除
	Entity box = editor.createEntity("Box");
	CHECK(editor.entities().size() == 6);
	editor.addComponent(box, "MeshRenderer");
	Entity copy = editor.duplicate(box);
	CHECK(editor.entities().size() == 7 && editor.displayName(copy) == "Box #2"); // 同じ名前は番号で区別
	editor.destroy(copy);
	CHECK(editor.entities().size() == 6);
	auto trees = editor.createFromPrefab("prefabs/crate.json");
	CHECK(trees.size() == 1 && editor.entities().size() == 7);
	CHECK(editor.createFromPrefab("prefabs/missing.json").empty() && editor.entities().size() == 7);

	// 保存 → 開き直すと同じ。プレイヤーは Physics を外したのでプレハブのつながりが切れて展開される
	CHECK(editor.saveAs(tmp, error));
	CHECK(!editor.isDirty());
	Json saved = db.readJson(tmp);
	CHECK(saved["entities"].size() == 4); // プレイヤー(展開) + 背景(プレハブ) + Box + 木箱(プレハブ)
	CHECK(saved["entities"][0].contains("components"));
	CHECK(saved["entities"][1] == Json::parse(R"({"prefab": "prefabs/background.json"})"));
	CHECK(saved["entities"][3] == Json::parse(R"({"prefab": "prefabs/crate.json"})"));
	CHECK(editor.open(tmp, error));
	CHECK(editor.entities().size() == 7);
	CHECK(editor.displayName(editor.entities()[0]) == "hero");

	// 再生して動いても、止めたら元に戻る(ForwardMove で右に進む)
	CHECK(editor.open("Field", error));
	player = editor.entities()[0];
	editor.update(1.0f / 60); // 止めている間は動かない
	CHECK(editor.getField(editor.entities()[0], "Transform", "position") == Json::parse("[100.0, 300.0, 0.0]"));
	editor.play();
	for (int i = 0; i < 30; i++) editor.update(1.0f / 60);
	CHECK(editor.getField(editor.entities()[0], "Transform", "position")[0].get<float>() > 100.0f);
	CHECK(!editor.canUndo());
	std::string err2;
	CHECK(!editor.save(err2)); // 再生中は保存しない
	editor.stop();
	CHECK(editor.getField(editor.entities()[0], "Transform", "position") == Json::parse("[100.0, 300.0, 0.0]"));

	// 一時停止中は進まず、1コマ送りで1フレームだけ進む
	editor.play();
	editor.update(1.0f / 60);
	CHECK(editor.getPlayFrame() == 1);
	editor.setPaused(true);
	float x0 = editor.getField(editor.entities()[0], "Transform", "position")[0].get<float>();
	for (int i = 0; i < 5; i++) editor.update(1.0f / 60);
	CHECK(editor.getPlayFrame() == 1);
	CHECK(editor.getField(editor.entities()[0], "Transform", "position")[0].get<float>() == x0);
	editor.stepFrame();
	editor.update(1.0f / 60);
	editor.update(1.0f / 60);
	CHECK(editor.getPlayFrame() == 2);
	CHECK(editor.getField(editor.entities()[0], "Transform", "position")[0].get<float>() > x0);
	CHECK(editor.isPaused());
	editor.setPaused(false);
	editor.update(1.0f / 60);
	CHECK(editor.getPlayFrame() == 3);
	editor.stop();
	CHECK(editor.getPlayFrame() == 0 && !editor.isPaused());
	editor.setPaused(true); // 止めている時は何もしない
	CHECK(!editor.isPaused());

	// ゲーム内の「終了」は再生を止めるだけ
	editor.play();
	EventBus::getInstance().emit<int>(Event::Game_Quit, 0);
	editor.update(1.0f / 60);
	CHECK(!editor.isPlaying());

	// 再生中のシーンの切り替え: 同じシーンでも World を作り直した回数が増え、無いシーンでは増えない
	editor.play();
	editor.update(1.0f / 60);
	{
		int builds = editor.getWorldBuildCount();
		editor.update(1.0f / 60);
		CHECK(editor.getWorldBuildCount() == builds);
		EventBus::getInstance().emit(Event::World_Change, std::string("Field"));
		editor.update(1.0f / 60);
		CHECK(editor.getWorldBuildCount() == builds + 1 && editor.getPlayScene() == "Field");
		EventBus::getInstance().emit(Event::World_Change, std::string("NoSuchScene"));
		editor.update(1.0f / 60);
		CHECK(editor.getWorldBuildCount() == builds + 1 && editor.getPlayScene() == "Field");
	}
	editor.stop();

	// 再生中に遅れた表示: 1/30 秒で2歩進み、同じシーンへ切り替わった歩で終わって次の表示は追いつかない
	{
		FixedStepClock clock;
		int knownBuilds = editor.getWorldBuildCount();
		auto show = [&](double elapsed) {
			render.clear();
			return runSteps(clock.advance(elapsed), clock, knownBuilds, input, render, [&] {
				editor.update(1.0f / 60);
				return editor.getWorldBuildCount();
			});
		};
		editor.play();
		CHECK(show(1.0) == 1);
		CHECK(show(1.0 / 30) == 2 && editor.getPlayFrame() == 3);
		EventBus::getInstance().emit(Event::World_Change, std::string("Field"));
		CHECK(show(1.0 / 30) == 1 && editor.getPlayFrame() == 4);
		CHECK(show(0.15) == 1);
		CHECK(show(1.0 / 30) == 2);
		// ゲームが終わった歩でも残りをやめる(止めた後の World を余分に動かさない)
		EventBus::getInstance().emit<int>(Event::Game_Quit, 0);
		CHECK(show(1.0 / 30) == 1 && !editor.isPlaying());
	}

	// System の並びを変える(知らない名前は元に戻る)
	auto systems = editor.systems();
	systems.pop_back();
	editor.setSystems(systems);
	CHECK(editor.systems().size() == 9);
	editor.setSystems({ "NoSuchSystem" });
	CHECK(editor.systems().size() == 9);

	std::filesystem::remove(tmp);

	// ---- 呼び名の番号と名前の変更
	{
		SceneEditor n(input, render, audio);
		CHECK(n.open("Field", error));
		n.duplicate(n.entities()[0]);
		auto names = n.displayNames();
		CHECK(names[0] == "player" && names.back() == "player #2");
		n.rename(n.entities().back(), "rival");
		CHECK(n.displayName(n.entities().back()) == "rival");
				n.recordUndo();
		n.setField(n.entities()[0], "PlayerControl", "actions", Json::parse(R"({"JUMP":"KEY_RETURN","MOVE_LEFT":"KEY_A","MOVE_RIGHT":"KEY_D","MOVE_UP":"KEY_W","MOVE_DOWN":"KEY_S","DASH":"KEY_LSHIFT"})"));
		auto keyChanges = n.changesFromSaved();
		CHECK(keyChanges.size() == 2 && keyChanges[0].field == "actions.JUMP" && keyChanges[0].after == "KEY_RETURN"); // 表は中の項目ごと(もう1件は複製した player #2)
		n.undo();
		// JSON で写す・貼る(AI とのやりとり用)
		Json copied = n.copyEntity(n.entities()[0]);
		CHECK(copied["prefab"] == "prefabs/player.json" && copied["overrides"]["Transform"]["position"][0] == 100.0);
		int pasted = 0;
		CHECK(n.pasteEntities(copied, pasted, error) && pasted == 1);
		CHECK(n.displayNames().back() == "player #2"); // 複製した方は rival に変えてある
		CHECK(n.pasteEntities(Json::parse(R"([{ "components": { "Name": { "name": "a" } } }, { "Name": { "name": "b" }, "Transform": {} }])"), pasted, error) && pasted == 2);
		CHECK(n.displayNames().back() == "b");
		size_t before = n.entities().size();
		CHECK(!n.pasteEntities(Json::parse(R"({ "components": { "Nope": {} } })"), pasted, error) && !error.empty());
		CHECK(n.entities().size() == before); // 間違いがあれば何も足さない
		n.undo();
		n.undo();
		CHECK(n.entities().size() == before - 3);
		n.rename(n.entities()[0], "hero");
		CHECK(n.displayNames()[0] == "hero");
		n.undo();
		CHECK(n.displayNames()[0] == "player");
		CHECK(n.isDirty());
	}

	// ---- 保存済みとの差・外で変わったファイル(assets のコピーで試す)
	{
		namespace fs = std::filesystem;
		fs::path copy = fs::temp_directory_path() / "gomi_editor_watch";
		fs::remove_all(copy);
		fs::copy(db.getRoot(), copy, fs::copy_options::recursive);
		db.setRoot(copy);
		auto writeText = [&](const std::string& id, const std::string& text) {
			std::ofstream(db.resolve(id), std::ios::binary) << text;
		};
		auto has = [](const std::vector<SceneChange>& list, SceneChange::Kind kind, const std::string& entity, const std::string& field = "") {
			for (auto& c : list)
				if (c.kind == kind && c.entity == entity && (field.empty() || c.field == field)) return true;
			return false;
		};
		using Kind = SceneChange::Kind;

		SceneEditor w(input, render, audio);
		CHECK(w.open("Field", error));
		CHECK(w.changesFromSaved().empty());
		CHECK(w.checkFiles().changed.empty()); // 最初は覚えるだけ

		// 項目の変更・Entity の追加・削除が、Entity・コンポーネント・項目の単位で出る
		Entity p = w.entities()[0];
		w.recordUndo();
		w.setField(p, "Transform", "position", Json::parse("[7, 8, 9]"));
		w.createEntity("box");
		auto changes = w.changesFromSaved();
		CHECK(changes.size() == 2);
		CHECK(has(changes, Kind::FieldChanged, "player", "position"));
		CHECK(has(changes, Kind::EntityAdded, "box"));
		CHECK(changes[0].text() == "player > Transform.position: [100.0,300.0,0.0] -> [7.0,8.0,9.0]");
		w.destroy(w.entities()[0]);
		CHECK(has(w.changesFromSaved(), Kind::EntityRemoved, "player"));
		w.undo();
		w.undo();
		w.undo();

		// 自分の保存は外の変更に数えない。保存したら差は無くなる
		p = w.entities()[0];
		w.recordUndo();
		w.setField(p, "Transform", "position", Json::parse("[1, 1, 0]"));
		CHECK(w.save(error));
		CHECK(w.changesFromSaved().empty());
		CHECK(w.checkFiles().changed.empty());

		// 外で変わった: 未保存の変更が無ければ読み直す(元に戻せる)
		Json scene = db.readJson("scenes/Field.json");
		scene["entities"][0]["overrides"]["Transform"]["position"] = Json::parse("[555, 1, 0]");
		writeText("scenes/Field.json", scene.dump(2));
		auto check = w.checkFiles();
		CHECK(check.reloaded && !check.sceneConflict && check.error.empty());
		CHECK(w.getField(w.entities()[0], "Transform", "position") == Json::parse("[555.0, 1.0, 0.0]"));
		CHECK(!w.isDirty() && w.canUndo() && w.changesFromSaved().empty());

		// 未保存の変更があれば待つ。外の変更が見え、「このまま」か「読み直す」を選べる
		w.recordUndo();
		w.setField(w.entities()[0], "Move", "maxSpeed", 1);
		scene["entities"][0]["overrides"]["Transform"]["position"] = Json::parse("[666, 1, 0]");
		writeText("scenes/Field.json", scene.dump(2));
		check = w.checkFiles();
		CHECK(check.sceneConflict && !check.reloaded && w.hasSceneConflict());
		CHECK(w.getField(w.entities()[0], "Move", "maxSpeed") == Json(1.0));
		auto outside = w.fileChanges();
		CHECK(outside.size() == 1 && has(outside, Kind::FieldChanged, "player", "position"));
		w.keepEdits();
		CHECK(!w.hasSceneConflict() && w.isDirty());
		CHECK(has(w.changesFromSaved(), Kind::FieldChanged, "player", "position")); // 保存すると 666 を上書きする所

		scene["entities"][0]["overrides"]["Transform"]["position"] = Json::parse("[777, 1, 0]");
		writeText("scenes/Field.json", scene.dump(4));
		CHECK(w.checkFiles().sceneConflict);
		CHECK(w.reloadFromFile(error));
		CHECK(!w.isDirty() && !w.hasSceneConflict());
		CHECK(w.getField(w.entities()[0], "Transform", "position") == Json::parse("[777.0, 1.0, 0.0]"));
		CHECK(w.getField(w.entities()[0], "Move", "maxSpeed") == Json(400.0));
		w.undo(); // 読み直す前の自分の変更に戻れる
		CHECK(w.getField(w.entities()[0], "Move", "maxSpeed") == Json(1.0));
		w.redo();

		// プレハブが外で変わった: 読み直し、シーン側の変更(overrides)は残す
		Json prefab = db.readJson("prefabs/player.json");
		prefab["entities"][0]["components"]["Move"]["maxSpeed"] = 123;
		writeText("prefabs/player.json", prefab.dump(2));
		check = w.checkFiles();
		CHECK(check.refreshed && check.error.empty());
		CHECK(w.getField(w.entities()[0], "Move", "maxSpeed") == Json(123.0));
		CHECK(w.getField(w.entities()[0], "Transform", "position") == Json::parse("[777.0, 1.0, 0.0]"));
		CHECK(w.changesFromSaved().empty());

		// 書きかけ・壊れたファイルは読まずに今のまま。直ったら読む
		writeText("prefabs/player.json", "{ \"entities\": [");
		check = w.checkFiles();
		CHECK(!check.error.empty() && !check.refreshed);
		CHECK(w.getField(w.entities()[0], "Move", "maxSpeed") == Json(123.0));
		CHECK(w.prefabField(w.entities()[0], "Move", "maxSpeed") == Json(123.0)); // プレハブとのつながりも残る
		prefab["entities"][0]["components"]["Move"]["maxSpeed"] = 321;
		writeText("prefabs/player.json", prefab.dump(2));
		CHECK(w.checkFiles().refreshed);
		CHECK(w.getField(w.entities()[0], "Move", "maxSpeed") == Json(321.0));

		// 再生中は調べない(止めてから)
		w.play();
		scene["entities"][0]["overrides"]["Transform"]["position"] = Json::parse("[888, 1, 0]");
		writeText("scenes/Field.json", scene.dump(2));
		CHECK(w.checkFiles().changed.empty());
		w.stop();
		CHECK(w.checkFiles().sceneConflict); // やり直しで未保存になっているので待つ

		// ---- プレハブにする・プレハブを開いて直す
		w.reloadFromFile(error);
		Entity box = w.createEntity("Box");
		w.addComponent(box, "MeshRenderer");
		w.setField(box, "Transform", "position", Json::parse("[3, 0, 0]"));
		CHECK(!w.saveAsPrefab(box, "scenes/bad.json", error)); // prefabs/ の下だけ
		CHECK(w.saveAsPrefab(box, "prefabs/box.json", error));
		Json boxFile = db.readJson("prefabs/box.json");
		CHECK(boxFile["entities"].size() == 1);
		CHECK(boxFile["entities"][0]["components"]["Name"]["name"] == "Box");
		CHECK(!boxFile["entities"][0]["components"]["Transform"].contains("rotation")); // 既定値の項目は書かない(scale の既定は 0 なので書かれる)
		CHECK(w.world().getPrefabLink(w.entities().back()) != nullptr);
		CHECK(w.save(error));
		Json saved = db.readJson("scenes/Field.json");
		CHECK(saved["entities"].back()["prefab"] == "prefabs/box.json");
		CHECK(w.checkFiles().changed.empty()); // 自分で書いたプレハブは外の変更に数えない

		CHECK(w.open("prefabs/box.json", error) && w.isPrefabMode());
		CHECK(w.entities().size() == 1 && w.displayName(w.entities()[0]) == "Box");
		w.play();
		CHECK(!w.isPlaying()); // プレハブは再生しない
		w.recordUndo();
		w.setField(w.entities()[0], "MeshRenderer", "color", Json::parse("[0.1, 0.2, 0.3]"));
		CHECK(w.changesFromSaved().size() == 1);
		CHECK(w.save(error));
		boxFile = db.readJson("prefabs/box.json");
		CHECK(boxFile.size() == 1 && boxFile.contains("entities")); // プレハブの形のまま
		CHECK(boxFile["entities"][0]["components"]["MeshRenderer"]["color"][2].get<float>() > 0.29f);
		CHECK(w.changesFromSaved().empty());
		CHECK(w.open("Field", error) && !w.isPrefabMode());
		CHECK(w.getField(w.entities().back(), "MeshRenderer", "color")[2].get<float>() > 0.29f); // シーンの配置に反映

		Project::getInstance().open(Project::findRoot(""));
		fs::remove_all(copy);
	}

	// ---- Resource: 再生中に変えても止めたら戻る。巻き戻しの状態に入る
	{
		ResourceRegistry::getInstance().add<TestStatus>("TestStatus").field("hp", &TestStatus::hp);
		auto& status = editor.getResources().get<TestStatus>();
		CHECK(status.hp == 10);
		status.hp = 8; // 止めている時の値(初期値)
		editor.play();
		CHECK(editor.world().resource<TestStatus>().hp == 8);
		Json state = editor.playState();
		CHECK(state["resources"]["TestStatus"]["hp"] == 8);
		editor.world().resource<TestStatus>().hp = 3;
		CHECK(editor.restorePlayState(state, error));
		CHECK(editor.getResources().get<TestStatus>().hp == 8);
		editor.world().resource<TestStatus>().hp = 1;
		editor.stop();
		CHECK(editor.getResources().get<TestStatus>().hp == 8);

		// 巻き戻すとメモリだけのセーブも戻る(覚えた時に無かったセーブは無い・あったセーブは覚えた時の中身)
		auto& save = SaveData::getInstance();
		save.setMemoryOnly(true);
		editor.play();
		Json noSave = editor.playState();
		editor.world().resource<TestStatus>().hp = 6;
		CHECK(save.save(editor.getResources()) && save.exists());
		editor.world().resource<TestStatus>().hp = 2;
		Json withSave = editor.playState();
		CHECK(save.save(editor.getResources()));
		CHECK(editor.restorePlayState(withSave, error));
		CHECK(save.memoryState()["save"]["resources"]["TestStatus"]["hp"] == 6);
		CHECK(editor.getResources().get<TestStatus>().hp == 2);
		Json old = withSave;
		old.erase("saves"); // キーの無い状態は空として戻す
		CHECK(editor.restorePlayState(old, error) && !save.exists());
		CHECK(editor.restorePlayState(withSave, error) && save.exists());
		CHECK(editor.restorePlayState(noSave, error));
		CHECK(!save.exists());
		// 作り直しで動く initialize が変えても、値もセーブも覚えた時のもの
		SystemRegistry::getInstance().add<TestInitializeSystem>("TestInitializeSystem");
		withSave["world"]["systems"].push_back("TestInitializeSystem");
		CHECK(editor.restorePlayState(withSave, error));
		CHECK(editor.getResources().get<TestStatus>().hp == 2);
		CHECK(save.memoryState()["save"]["resources"]["TestStatus"]["hp"] == 6);
		editor.stop();
		save.setMemoryOnly(false);

		// 見本の resources.json はゲームのコードの PlayerStatus を書いているので、コードを読まないこのテストでは読めない(値は今のまま)
		CHECK(!editor.loadResources(error) && error.find("resources.json: unknown resource \"PlayerStatus\"") != std::string::npos);
		CHECK(editor.getResourceError() == error && editor.getResourceField("TestStatus", "hp") == 8);
		// 初期値の編集: 元に戻す・やり直す・未保存の印
		editor.getResources().reset();
		CHECK(!editor.isResourcesDirty());
		CHECK(editor.getResourceField("TestStatus", "hp") == 10);
		CHECK(editor.getResourceField("TestStatus", "nope").is_null());
		editor.recordResourceUndo();
		CHECK(editor.setResourceField("TestStatus", "hp", 4));
		CHECK(editor.isResourcesDirty() && editor.getResourceField("TestStatus", "hp") == 4);
		CHECK(!editor.setResourceField("TestStatus", "hp", "bad", &error));
		CHECK(editor.getResourceField("TestStatus", "hp") == 4);
		editor.undo();
		CHECK(editor.getResourceField("TestStatus", "hp") == 10 && !editor.isResourcesDirty());
		editor.redo();
		CHECK(editor.getResourceField("TestStatus", "hp") == 4 && editor.isResourcesDirty());
		editor.getResources().clear();
		ResourceRegistry::getInstance().truncate(0);
	}

	// ---- アニメーションのプレビュー: 止めたまま動かし、保存・元に戻すにはプレビューの途中の値が入らない
	{
		std::string error;
		CHECK(editor.open("Field", error));
		Entity bot = editor.createEntity("bot");
		CHECK(editor.addComponent(bot, "Renderer") && editor.addComponent(bot, "SpriteAnimation"));
		CHECK(editor.setField(bot, "Renderer", "path", "images/bot_walk.png"));
		CHECK(editor.setField(bot, "SpriteAnimation", "clips", Json::parse(R"({"walk":"animations/bot_walk.json","jump":"animations/bot_jump.json"})")));
		CHECK(editor.setField(bot, "SpriteAnimation", "clip", "walk"));
		Json before = editor.copyEntity(bot);
		CHECK(!editor.isAnimationPreviewing() && editor.animationPreviewFrame() == -1);

		CHECK(editor.startAnimationPreview(bot, error));
		CHECK(editor.isAnimationPreviewing() && editor.isAnimationPreviewRunning() && editor.animationPreviewFrame() == 0);
		editor.update(1.0f / 12 * 2.5f); // 12fps で 2.5 コマ分 → 2 コマ目
		CHECK(editor.animationPreviewFrame() == 2);
		CHECK(editor.getField(bot, "Renderer", "uv") != Json::parse("[0, 0, 1, 1]")); // 絵が切り出されている
		CHECK(editor.copyEntity(bot) == before); // 書き出した結果はプレビュー前と同じ
		std::string savedPath = (std::filesystem::temp_directory_path() / "gomi_preview_test.json").generic_string();
		CHECK(editor.saveAs(savedPath, error));
		CHECK(editor.isAnimationPreviewing() && editor.animationPreviewFrame() == 2); // 保存してもプレビューは続く
		Json written = db.readJson(savedPath);
		std::string dump = written.dump();
		CHECK(dump.find("bot_walk.png") != std::string::npos && dump.find("\"uv\"") == std::string::npos && dump.find("\"time\":0.0") != std::string::npos); // プレビューのコマ・time が入っていない
		CHECK(editor.changesFromSaved().empty());
		std::filesystem::remove(savedPath);
		// プレハブとして保存しても、プレビューの値は World に残らない(プレビューは止まる)
		CHECK(editor.saveAsPrefab(bot, "prefabs/_editor_test_bot.json", error));
		bot = editor.entities().back(); // プレハブの配置になって Entity が作り直される
		CHECK(!editor.isAnimationPreviewing() && editor.getField(bot, "Renderer", "path") == Json("images/bot_walk.png") && editor.getField(bot, "SpriteAnimation", "time") == Json(0.0));
		CHECK(editor.startAnimationPreview(bot, error));
		editor.update(1.0f / 12 * 2.5f);
		editor.setAnimationPreviewRunning(false);
		editor.update(1.0f);
		CHECK(editor.animationPreviewFrame() == 2); // 止めたら進まない
		CHECK(editor.stepAnimationPreview(bot, 1, error) && editor.animationPreviewFrame() == 3);
		CHECK(editor.stepAnimationPreview(bot, -4, error) && editor.animationPreviewFrame() == 7); // ループは端でつながる
		editor.stopAnimationPreview();
		CHECK(!editor.isAnimationPreviewing());
		CHECK(editor.getField(bot, "Renderer", "uv") == Json::parse("[0, 0, 1, 1]") && editor.getField(bot, "SpriteAnimation", "time") == Json(0.0));
		CHECK(editor.getField(bot, "Renderer", "path") == Json("images/bot_walk.png"));

		// ループしないクリップは端で止まる。編集を始めるとプレビューは元に戻る
		CHECK(editor.setField(bot, "SpriteAnimation", "clip", "jump"));
		CHECK(editor.stepAnimationPreview(bot, 99, error) && editor.animationPreviewFrame() == 3);
		CHECK(editor.getField(bot, "Renderer", "path") == Json("images/bot_jump_03.png"));
		editor.recordUndo();
		CHECK(!editor.isAnimationPreviewing() && editor.getField(bot, "Renderer", "path") == Json("images/bot_walk.png"));
		// 再生を始める時・別の Entity を選ぶ時も戻る
		CHECK(editor.startAnimationPreview(bot, error));
		editor.play();
		CHECK(!editor.isAnimationPreviewing());
		editor.stop();
		bot = editor.entities().back();
		Entity other = editor.createEntity("other");
		CHECK(!editor.startAnimationPreview(other, error)); // SpriteAnimation が無い
		CHECK(!editor.isAnimationPreviewing());
		editor.undo();
		editor.undo();
		CHECK(editor.open("Field", error));
		std::filesystem::remove(db.getRoot() / "prefabs/_editor_test_bot.json");
	}

	// ---- クリップを作る
	{
		std::string error;
		const AssetID sheetId = "animations/_editor_test_sheet.json", seqId = "animations/_editor_test_seq.json";
		CHECK(editor.createSheetClip(sheetId, "images/bot_walk.png", 4, 2, 0, 10, error));
		Json sheet = db.readJson(sheetId);
		CHECK(sheet["columns"] == 4 && sheet["rows"] == 2 && sheet["count"] == 8 && sheet["fps"] == 10 && sheet["sheet"] == "images/bot_walk.png");
		CHECK(AnimationClip::load(sheetId) && AnimationClip::load(sheetId)->frames.size() == 8);
		CHECK(!editor.createSheetClip(sheetId, "images/bot_walk.png", 0, 2, 0, 10, error));
		CHECK(!editor.createSheetClip("animations/_editor_test_bad.json", "images/missing.png", 4, 2, 0, 10, error)); // 画像が無い
		CHECK(!db.exists("animations/_editor_test_bad.json"));
		CHECK(editor.createSequenceClip(seqId, "images/bot_jump_", 8, error));
		Json seq = db.readJson(seqId);
		CHECK(seq["frames"].size() == 4 && seq["frames"][0] == "images/bot_jump_00.png" && seq["fps"] == 8);
		CHECK(!editor.createSequenceClip(seqId, "images/nothing_", 8, error));
		std::filesystem::remove(db.getRoot() / "animations/_editor_test_sheet.json");
		std::filesystem::remove(db.getRoot() / "animations/_editor_test_seq.json");
		AnimationClip::clearCache();
	}

	// ---- 動画を連番にする(ffmpeg は偽物。引数を記録して png を作るふり)
	{
		std::string error;
		const std::filesystem::path video = db.getRoot() / "_editor_test_video.mp4";
		{ std::ofstream(video) << "x"; }
		std::vector<std::string> seen;
		int fakeCode = 0;
		editor.setProcessRunner([&](const std::vector<std::string>& args, std::string&) {
			seen = args;
			if (fakeCode == 0)
				for (int i = 1; i <= 3; i++)
				{
					char buf[64];
					snprintf(buf, sizeof(buf), "_editor_test_vid_%05d.png", i);
					std::filesystem::copy_file(db.getRoot() / "images/bot_jump_00.png", db.getRoot() / "images/_editor_test_vid" / buf, std::filesystem::copy_options::overwrite_existing);
				}
			return fakeCode;
		});
		std::filesystem::create_directories(db.getRoot() / "images/_editor_test_vid");
		auto has = [&](const std::string& s) { return std::find(seen.begin(), seen.end(), s) != seen.end(); };
		CHECK(editor.importVideo(video.string(), "_editor_test_vid", 6, 1, 3, error));
		CHECK(has("-ss") && has("-t") && has("fps=6.000000"));
		Json clip = db.readJson("animations/_editor_test_vid.json");
		CHECK(clip["frames"].size() == 3 && clip["frames"][0] == "images/_editor_test_vid/_editor_test_vid_00001.png" && clip["fps"] == 6);
		CHECK(AnimationClip::load("animations/_editor_test_vid.json") && AnimationClip::load("animations/_editor_test_vid.json")->frames.size() == 3);
		// 失敗: ffmpeg が無い(-1)・失敗(1)・引数が不正・動画が無い。画像は残さない
		CHECK(!editor.importVideo(video.string(), "_editor_test_vid", 6, 0, 0, error) && error.find("already exists") != std::string::npos); // 同じ名前は断る
		CHECK(!editor.importVideo(video.string(), "a%d", 6, 0, 0, error));
		fakeCode = -1;
		CHECK(!editor.importVideo(video.string(), "_editor_test_vid2", 6, 0, 0, error) && error.find("ffmpeg") != std::string::npos);
		CHECK(!std::filesystem::exists(db.getRoot() / "images/_editor_test_vid2") && !db.exists("animations/_editor_test_vid2.json"));
		fakeCode = 1;
		CHECK(!editor.importVideo(video.string(), "_editor_test_vid2", 6, 0, 0, error));
		CHECK(!std::filesystem::exists(db.getRoot() / "images/_editor_test_vid2"));
		CHECK(!editor.importVideo(video.string(), "a/b", 6, 0, 0, error));
		CHECK(!editor.importVideo(video.string(), "x", 0, 0, 0, error));
		CHECK(!editor.importVideo(video.string(), "x", 6, 3, 2, error));
		CHECK(!editor.importVideo((db.getRoot() / "nothing.mp4").string(), "x", 6, 0, 0, error));
		editor.setProcessRunner(nullptr);
		std::filesystem::remove(video);
		std::filesystem::remove_all(db.getRoot() / "images/_editor_test_vid");
		std::filesystem::remove(db.getRoot() / "animations/_editor_test_vid.json");
		AnimationClip::clearCache();
	}

	if (failures == 0) std::cout << "EditorTest: all passed" << std::endl;
	return failures == 0 ? 0 : 1;
}
