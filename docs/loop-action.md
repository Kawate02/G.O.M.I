# ループアクション向けのエンジン機能

2D横スクロールのループアクション(1画面のボス戦を、死んでもう一周できる所から)を G.O.M.I で作るために足す機能の形。段階1の3機能(固定ステップ・モーション・Resource の個別リセットとセーブ)を書く。段階2・3は形の案と段階1との境目まで(検証要項はそれぞれの段階で書く)。

- この文書は設計で、まだ実装していない(0.2.2 には入っていない)。実装は段階ごとに進め、入った版でこの行を直す
- 何が既にあり何が足りないかの調査は、知見DBの「G.O.M.Iで2D横スクロールのループアクションを作る時に既にあるものと足りないもの」

## 共通の決まり

1. エンジンは時間を進めて知らせるだけ。無敵・受け流し・周回のような意味は `game/` に書き、エンジンのコードにその言葉を入れない
2. JSON に条件や分岐を書かない(区間の数字と名前だけ)
3. フレーム番号は整数で Component に持つ。Entity を指す状態(当て済みの相手)だけは、`CollisionSystem` と同じく System の `runState`(保存した順の番号)に持つ。Component に Entity を持つと、保存し直した時に番号が変わるため
4. 3つとも足すだけの機能にする。使わないシーンの動きと、既存の再現テストの基準は変えない
5. 記録と再現テストの間(本体の `--record`・`--replay`、エディタの ● 記録と再現テスト)は本物のセーブを読み書きしない。エディタの普通の ▶ 再生は含まない
6. 後の段階が段階1を変えずに済むように段階1で守ることは、下の「段階1で先に守ること」に書く

## 段階1-1 固定ステップ

通常プレイも World を 1/60 秒ずつ進める。実測では負荷なしでも 3〜6% のフレームで Δt が 5% より外れ、移動(秒)とモーション(フレーム)の進みがずれるため。

### 形

- 普通のプレイで World に渡す Δt は `1.0f / TARGET_FPS`(1/60 秒)。実測の Δt は World に渡さない
- **1表示につき1歩が基本**。実測の時間を貯めて割る作りにはしない(15.5ms の表示で0歩・次で2歩になり、今は無いカクつきが出るため)
- 遅れは「実測の経過 − 1/60 秒」を足して貯める(早い表示は引く。0 より下にはしない)。貯めた遅れが1歩ぶん(1/60 秒)以上になった表示だけ、余分に歩いて返す
- 余分に歩くのは1表示につき `MAX_CATCHUP_STEPS`(初めの値 3)まで。それでも残る遅れは捨てる(早送りにしない)
- **読み込みで止まった分は追いつかない**。World を作り直した表示(起動して最初の表示と、シーンを切り替えた表示。死んで同じシーンを頭から始め直す時も)では、その表示の残りの歩をやめて時計を `reset()` する。`reset()` は貯めた遅れを 0 にし、次の `advance` に経過を見させない(必ず 1 を返し、遅れも貯めない)。読み込みは `world.update` の中で起き、かかった時間は「次の表示」の実測の経過に入るので、遅れを 0 にするだけでは次の表示で追いついてしまうため。作った直後の時計も `reset()` の後と同じ
- World を作り直したかは、`WorldManager`(エディタは `SceneEditor`)が返す「World を作り直した回数」が、ループの覚えている値と変わったかで見る。シーンの名前では見ない(同じシーンへの切り替えを見逃すため)。ループの覚える値は 0 から始め、最初の読み込みで回数が 1 になるので、起動して最初の表示も同じ決まりで `reset()` される(最初の描画で止まった分も追いつかない)。回数は状態の JSON にも巻き戻しの状態にも入れない
- **追いつかない時**(1表示=1歩。時計は使わない)
  - 本体: `--record`・`--replay`・`--fixed-dt`・`--no-wait`・`--screenshot` のどれかがある時
  - エディタ: 記録している間(ボタン・コマンドのどれで始めても)、再現テストを流している間(歩数は今の `replaySteps()` のまま)、「Δt を 1/60 秒に固定」がオンの時、`--fixed-dt` がある時
  - だから記録の形(`frame` は歩の番号)も既存の基準も変わらない
- 追いつかない時の Δt は今と同じ決まり。`--fixed-dt <fps>` は 1/fps 秒、再生は記録の `fps` から 1/fps 秒、記録は 1/60 秒(`--fixed-dt` があればそれ)。変わるのは、どれも無い起動(`--no-wait`・`--screenshot` だけ)に、実測の Δt ではなく 1/60 秒が渡ること
- エディタは再生中だけこの決まりで進める。止めている時は今と同じく実測の Δt を渡す(プレビューとエディタのカメラ用)。歩が進まない表示(止めている・一時停止)では時計を `reset()` する(再開した表示が追いつかないように)

### 1表示の手順(本体)

1. 実測の経過を取り、歩数を決める(追いつかない時は 1、それ以外は `clock.advance(経過)`)
2. 歩ごとに、歩の番号を 1 増やして次をする
   1. 2歩目以降は、先に前の歩の後始末をする。音の命令を `audioQueue` に積む(捨てない)、`renderQueue.clear()`(描画の命令は歩ごとに積まれるので、最後の歩の分だけ描く)、`EventBus` の片付け(1表示1歩の時に表示の終わりでしているのと同じ)、`inputState.carryToNextStep()`
   2. `debug.apply(番号)` と `--save-scene`(番号)を掛けてから `world.update` を呼ぶ
   3. World を作り直した回数が覚えている値と変わっていたら、値を覚え直し、`clock.reset()` して残りの歩をやめる(切り替えは `world.update` の頭で起き、新しいシーンの最初の1歩は同じ呼び出しの中で済んでいる)
3. 最後の歩の番号で、描画・スクリーンショット・確認点・`--frames` の終了を見る

歩を回す所(2 の後始末・作り直しの確かめ・残りをやめる)は関数に出し、本体とエディタの普通の再生の両方が使う。窓なしのテストはこの関数を呼ぶ(置き場は `FixedStep.h`・`.cpp`。引数の形は実装で決める)。

### 入力・記録・描画との関係

- 本体(`GomiEngine.exe`)では、記録・再生・`debug.apply`(`--key`・`--click`)・`--save-scene`・`--screenshot`・`--frames` のフレーム番号は「World の歩の番号」。今は1表示=1歩なので番号は同じ
- エディタの番号は今のまま変えない。記録・再現テストの番号は「再生してから進めた歩の番号」(`getPlayFrame()`)、`debug.apply`・`--screenshot`・`--command`・`--frames` の番号は「画面の表示の番号」(再生していない時も進む)。余分に歩いた表示でも表示の番号は 1 しか進まない
- 同じ表示の2歩目以降は、押した瞬間・離した瞬間・マウスの動き・ホイールを消してから渡す(`deltakey = key`、`deltaPosition = 0`、`deltaWheel = 0`)。押しっぱなしは届く。押した瞬間が2回届かないようにするため。本体はその後に `debug.apply(その歩の番号)` を掛ける(`--key 31:Z` が余分の歩に当たっても押した瞬間が届く)
- スクリーンショットは番号の完全一致で撮る(`DebugOptions::screenshotsAt`)ので、余分に歩く表示があると途中の歩を指定した分が撮られない。だから本体は `--screenshot` がある時は追いつかない(指定した歩の画面がそのまま撮れる)。確認点は再生の時だけなので1歩
- `--frames n` は歩の番号が n 以上になった表示で終わる。追いついた表示では n を超えて終わることがある(ちょうど n 歩で止めたい時は `--fixed-dt` を付ける)

### 関数の入口

```cpp
// GomiEngine/FixedStep.h(窓なしで試せる。Game とエディタの両方が使う)
class FixedStepClock
{
public:
	explicit FixedStepClock(double step = 1.0 / TARGET_FPS, int maxCatchUp = MAX_CATCHUP_STEPS);
	/// 前の表示からの実測の秒を渡し、この表示で World を進める回数(1 〜 1 + maxCatchUp)を返す。
	/// 作った直後と reset() の後の最初の1回は、渡された秒を見ずに 1 を返す(遅れも貯めない)
	int advance(double elapsedSeconds);
	/// 貯めた遅れを捨て、次の advance に経過を見させない(World を作り直した表示・歩が進まなかった表示で呼ぶ)
	void reset();
};

// GomiEngine/InputState.h
/// 同じ表示の2歩目以降に渡す入力にする(押した瞬間・離した瞬間・マウスの動きを消す)
void InputState::carryToNextStep();

// GomiEngine/WorldManager.h と GomiEngine/SceneEditor.h(同じ名前で両方に足す)
/// World を作り直した回数。最初の読み込みで 1 になり、同じシーンへの切り替えでも増える。読めずに切り替わらなかった時は増えない。
/// SceneEditor は rebuild のたびに増やす(元に戻す・巻き戻しでも増える。どれも止まった後なので追いつかなくてよい)
int getWorldBuildCount() const;

// GomiEngine/DebugOptions.h
/// 遅れた時に余分に歩いてよい起動か(--record・--replay・--fixed-dt・--no-wait・--screenshot のどれも無い時だけ true)
bool DebugOptions::allowsCatchUp() const;
```

### 触るファイル

- 足す: `GomiEngine/FixedStep.h`・`FixedStep.cpp`、`tests/FixedStepTest.cpp`
- 変える: `GomiEngine/Game.cpp`(`run` のループ)、`GomiEngine/InputState.h`、`GomiEngine/Const.h`(`MAX_CATCHUP_STEPS` を足し、`Game.h` にある `TARGET_FPS` をここへ移す)、`GomiEngine/WorldManager.h`・`.cpp` と `GomiEngine/SceneEditor.h`・`.cpp`(World を作り直した回数)、`GomiEngine/DebugOptions.h`(`allowsCatchUp`)、`Editor/EditorApp.cpp`(再生中の歩数を同じ時計で決める。「Δt を 1/60 秒に固定」は「追いつかない」の意味になる)、`CMakeLists.txt`

### やらないこと

- 描画の補間(歩と歩の間の位置を混ぜる)。表示は60に合わせているので要らない
- 60 以外の歩幅、ゲームごとの歩幅の設定(`--fixed-dt` と記録の `fps` は今のまま)
- 記録・再生の間の追いつき
- 途中の歩のスクリーンショット(余分に歩いた表示の、最後でない歩の画面は描かない)

### 検証要項

- 検証: `advance(1/60)` を続ける → 毎回 1
- 検証: `advance(0.0155)` の次に `advance(0.0178)` → どちらも 1(揺れを歩数に写さない)
- 検証: 1回の表示に 1/30 秒かかる → World は2回進み、押した瞬間の入力は1回だけ届く
- 検証: 1秒止まる → その表示は 1 + `MAX_CATCHUP_STEPS` 回で止まり、次の表示は 1 回(早送りにならない)
- 検証: 作った直後の時計に `advance(1.0)` → 1(起動して最初の表示は追いつかない)
- 検証: `reset()` の直後に `advance(0.15)` → 1、その次の `advance(1/60)` → 1(読み込みの時間を遅れに入れない)
- 検証: シーンを切り替えた表示 → 読み込みに 150ms かかっても次の表示は 1 回
- 検証: 同じシーンへ切り替える → World を作り直した回数が 1 増える。無いシーンへ切り替える → 増えない(`WorldManager` と、再生中の `SceneEditor` の両方)
- 検証: 2歩進むはずの表示の1歩目で同じシーンへ切り替わる → その表示は1歩で終わり、次の表示は経過が 150ms でも 1 回
- 検証: `--screenshot` だけを付けた起動 → `allowsCatchUp()` が false(`--record`・`--replay`・`--fixed-dt`・`--no-wait` も1つずつ false。どれも無ければ true)
- 検証: `tools/verify.sh` が基準の更新なしで通る

## 段階1-2 モーション

技1つぶんの「全体のフレーム数・絵・区間」を JSON に書き、エンジンがフレームを進めて区間の出入りと当たりを知らせる。自機もボスも同じ形。

### データ形式: `assets/motions/<名前>.json`

```json
{
  "frames": 32,
  "clip": "slash",
  "windows": [
    { "name": "hit", "from": 8, "to": 11, "box": [40, 8, 72, 24], "tag": "PLAYER_ATTACK" },
    { "name": "cancel", "from": 22, "to": 32 }
  ]
}
```

| 項目 | 意味 |
|---|---|
| `frames` | 全体のフレーム数(1 以上の整数)。フレームは 1 から `frames` まで |
| `clip` | 任意。その Entity の `SpriteAnimation.clips` の名前。省略すると絵を変えない |
| `windows` | 任意。区間の並び。重なってよい。同じ `name` を2回書いてよい(多段の当たり) |
| `windows[].name` | 区間の名前。意味は `game/` が決める(`hit`・`cancel`・`invincible` など) |
| `windows[].from`・`to` | 両端を含む。`1 <= from <= to <= frames` |
| `windows[].box` | 任意。当たりの箱 `[x, y, 幅, 高さ]`(数4つ。幅と高さは 0 より大きい)。`Transform.position` からのずれで、`Collision` の箱と同じく角と大きさ。z は `Transform.position.z`、厚さは 0(2D はどれも z が 0 なので当たる。`checkAABB` は z も比べるので、z の違う相手には、相手の箱の z の範囲に入っている時だけ当たる) |
| `windows[].tag` | `box` がある時は必須。箱が持つタグ(`project.json` の `tags`)。当たる相手は `collision_rules.json` の TRIGGER のルールでこのタグと組になっているタグ |

- 知らない項目・`from` が `to` より後・`frames` を超える区間・`box` があって `tag` が無い・知らないタグ・`box` が数4つでない・`box` の幅か高さが 0 以下は、ファイル名つきのエラー(`AnimationClip::parse` と同じ厳しさ)。幅が負の箱は調べるマスが1つも無くなり、黙って当たらなくなるので読む時に止める
- 条件・分岐・次の技の名前は書かない。次に何を出すかは `game/` が決める
- `box` の数字は `Transform.scale` を掛けた後の大きさで書く(`Collision` と同じ)。絵を3倍で描くなら、絵の上の 60px は 180

### Component `Motion`

```cpp
struct MotionComponent
{
	std::map<std::string, std::string> motions; //名前 → パス(例: "slash": "motions/slash.json")
	std::string motion;   //今流している名前(空なら何もしない)
	int frame = 0;        //今のフレーム(1 〜 frames)。0 は始めた直後でまだ進んでいない
	bool flipX = false;   //箱を左右に返すか(向き。ゲームが書く)
	float mirrorX = 0;    //返す時の軸。Transform.position.x からのずれ(絵を Renderer.flipX で返すなら「1コマの幅 × 横の scale ÷ 2」)
	bool paused = false;  //true の間はフレームを進めない(ヒットストップ用。意味はゲームが決める)
};
```

`motion`・`frame` は `runtime` で登録する(エディタでは読むだけ。状態の JSON には入るので巻き戻しで戻る)。`SpriteAnimation` の `time` と同じ扱い。

### System `MotionSystem` の1歩

シーンの `systems` では `CollisionSystem` の後、`SpriteAnimationSystem` の前、当たりを受けるゲームの System の前に置く。

`Motion` と `Transform` を持つ Entity を Entity の順(`Entity::operator<`。ID → 世代)に1体ずつ、次の手順で進める。

1. `motion` が空なら何もしない。流している技が読めない(`motions` に無い名前・読めないファイル)なら、イベントを出さずに `motion` を空・`frame` を 0 にし、その Entity の当て済みの相手を忘れて終える(`stopMotion` と同じ。下の「技の JSON の読み込み・読み直し・読めない時」)。`paused` なら何もしない
2. `frame` を 1 進める。1 になった歩は `START` を出し、その Entity の当て済みの相手を全部忘れる(1フレーム目から当たる区間の技を出し直した時にも当たるように)
3. `frame == from` の区間に `ENTER`、`frame == to + 1`(`to` が `frames` の区間は、終わりの歩)に `EXIT` を出す
4. `frames` を超えたら `END` を出して `motion` を空にし、`frame` を 0 にして、この歩はここで終える
5. `clip` があり `SpriteAnimation` を持っていれば、`clip` をその名前、`time` を `(frame - 1 + 0.01) / 60` 秒、`playing` を false にする(絵はフレーム番号から決まる。巻き戻しとヒットストップでずれない)。境目ちょうどの `(frame - 1) / 60` は書かない。`AnimationClip::frameAt` が float で掛け直すので前のコマに丸まることがあり、60fps の絵は64フレーム目、30fps は127フレーム目から1コマずれる
6. 今のフレームが中にある `box` つきの区間ごとに(JSON に書いた順)、箱(`flipX` なら `mirrorX` を軸に返す)で相手を調べ(`queryBox` が返す Entity の順)、その区間に入ってからまだ当てていない相手にだけ `MotionHitEvent` を出す。当てた相手は System が覚え、区間を出たら忘れる

**イベントの並びはこの手順の順で決まる**。`MotionEvent` は、技を出した Entity の順 → その中で `START`、区間を書いた順に `ENTER`・`EXIT`、`END`。`MotionHitEvent` は、技を出した Entity の順 → 区間を書いた順 → 相手の Entity の順。`ComponentArray` の並び(Entity を消すと末尾と入れ替わる)やマスに登録した順を、そのままイベントの順にしない(消した後に巻き戻すと並びが変わるため。`CollisionSystem` が set で揃えているのと同じ理由)

### 技の終わりと切り替え(試作で分かった動き。このまま仕様にする)

- **技の終わりには、何も流れない歩が1回挟まる**。`frames` フレーム目を見せた次の歩で `END` を出して空にするので、`MotionSystem` より前に動く System(入力を見る所)は、その歩ではまだ流れていると見る。次の技が出るのは早くても `END` の次の歩で、技1つの硬さは `frames + 1` 歩になる。間を空けずにつなげたい技は、`cancel` のような区間を最後のフレームまで書き、`game/` が `inMotionWindow` を見て `playMotion` を呼ぶ
- **途中で `playMotion`・`stopMotion` を呼ぶと、中にいた区間の `EXIT` も、流していた技の `END` も出ない**(新しい技の `START` は、次に `MotionSystem` が動いた時に出る。`MotionSystem` より前に動く System から `playMotion` を呼べば同じ歩、後ろから呼べば次の歩)。`ENTER` と `EXIT` が必ず対になるのは、技が最後まで流れた時だけ。「区間の間だけ何かする」(無敵・受け流しなど)は `ENTER` で立てて `EXIT` で下ろす書き方にせず、毎歩 `inMotionWindow` で聞く

当たりの箱は Entity にしない。箱で直接調べる(Entity を出すと状態の JSON が増え、消し忘れが起きるため)。

### 技の JSON の読み込み・読み直し・読めない時

- **読み込み**: `MotionClip::load(パス)` は読んだ結果をパスごとに覚える(`AnimationClip::load` と同じ。実体は GomiCore に置き、DLL をまたいで1つ)。読めないファイルは `AssetDatabase::warnOnce` で1回ログに出し、読めなかったことも覚える(毎歩読み直さない)。`tag` は読んだ時のビット(`TagSet`)で覚える
- **読み直し**: `MotionClip::clearCache()` が覚えを全部捨てる。呼ぶ所は2つ
  - `SceneEditor::checkFiles()` が外で変わったファイルを1つでも見つけた時(`changed` が空でない時。プレハブなどの作り直しより前)。`checkFiles` は `assets/` の下の `.json` 全部と `project.json` を見ているので、技の JSON を直した時にも、`project.json` の `tags` の並びを変えた時(覚えたビットが別のタグを指す)にも効く
  - `ResourceManager::unloadAll()`(`AnimationClip::clearCache()` の隣)
- `checkFiles` は再生中は調べない(今の動き)。再生中に直した JSON は、止めた後の次の ▶ から効く。本体(GomiEngine.exe)は起動中に読み直さない
- **読めない時は、流さないか、空に戻す**(流したまま止まると `isMotionFinished` が false のままになり、ゲームが操作を受け付けなくなるため)
  - `playMotion` は、読めない技(`load` が `nullptr`)を流さない。知らない名前と同じく、エラーを1回ログに出して今のまま
  - `MotionSystem` は、流している技が読めなければ空に戻す(上の手順1)。`playMotion` を通らずに `motion` が書かれた時(シーンの JSON・巻き戻し)と、再生中でない間に読み直して壊れた時のため
  - `inMotionWindow` は false、`isMotionFinished` は空に戻った後 true

### 関数の入口

```cpp
// GomiEngine/MotionSystem.h(ゲームのコードから使うのはこの4つ)
/// name の技を最初から流す(流している技があれば替える。その技の END・EXIT は出ない)。知らない名前・読めない技・Motion が無い時はエラーを1回ログに出して今のまま
void playMotion(World& world, Entity entity, const std::string& name);
/// 流している技をやめる(END も、中にいた区間の EXIT も出さない)
void stopMotion(World& world, Entity entity);
/// 今のフレームが window という名前の区間の中か(区間の意味はゲームが決める)。流していない時・読めない時は false
bool inMotionWindow(World& world, Entity entity, const std::string& window);
/// 何も流していないか
bool isMotionFinished(World& world, Entity entity);

// GomiEngine/MotionEvent.h(world.event().motions() / motionsOf(e) / motionHits() で受ける。フレームの終わりに消える)
enum class MotionPhase : uint8_t { START, ENTER, EXIT, END };
struct MotionEvent { Entity self; std::string motion; std::string window; MotionPhase phase; }; //START・END は window が空
struct MotionHitEvent { Entity self; Entity other; std::string motion; std::string window; };

// GomiEngine/MotionClip.h(技1つぶんの JSON を読んだもの)
struct MotionClip
{
	/// 知らない項目・範囲の間違いは source つきの例外
	static MotionClip parse(const Json& json, const std::string& source);
	/// 読んだ結果をパスごとに覚える。読めなければ警告を1回出して nullptr(それも覚える)
	static const MotionClip* load(const AssetID& path);
	/// 覚えを全部捨てる(次の load で読み直す)
	static void clearCache();
};

// GomiEngine/CollisionContext.h(今の queryAt は Entity 自身の形でしか調べないので、箱を渡せる口を足す)
/// box と重なる、otherTag を持つ Entity を Entity の順(ID → 世代)で返す。ignore を渡すと、その Entity は結果に入れない
/// (「無し」は nullopt。Entity{} は {0,0} で、World が最初に作る本物の Entity と同じなので既定値にしない)
CollisionHit queryBox(World& world, const Box& box, TagSet otherTag, std::optional<Entity> ignore = std::nullopt);

// GomiEngine/FrameWindows.h(フレームと区間を進める所。段階2の演出と共有する)
struct FrameWindow { std::string name; int from = 0; int to = 0; };
/// windows を読んで確かめる(範囲の間違いは source つきの例外)。.cpp を足さず inline で .h に置く(複数の .cpp から include しても二重定義にならない)
inline std::vector<FrameWindow> parseFrameWindows(const Json& windows, int frames, const std::string& source);
inline bool inFrameWindow(const FrameWindow& w, int frame) { return w.from <= frame && frame <= w.to; }
```

- 上のコメントは、そのままヘッダーに写してよい言葉だけで書いてある(共通の決まり1。「キャンセルできるか」のような使い道はこの文書の本文にだけ書き、`GomiEngine/` のコメントには書かない)
- `queryBox` は調べる所を `queryAt` と共有するが、`queryAt` が返す順(マスに登録した順)は変えない。Entity の順に並べ直すのは `queryBox` の結果だけ(既存の動きを変えない)

### 触るファイル

- 足す: `GomiEngine/MotionComponent.h`・`MotionClip.h`・`MotionClip.cpp`(JSON を読む・覚える)・`MotionSystem.h`・`MotionSystem.cpp`・`MotionEvent.h`・`FrameWindows.h`、`tests/MotionTest.cpp`、`samples/Demo` のシーン1つと `assets/motions/`・再現テスト
- 変える: `GomiEngine/CollisionContext.h`・`.cpp`(`queryBox`。`queryAt` の中の調べる所を共有する)、`WorldEventBus.h`(イベント2つ)、`ComponentRegistration.cpp`、`SystemRegistry.cpp`、`ComponentType.h`、`SceneEditor.cpp`(`checkFiles` から `MotionClip::clearCache()`)、`ResourceManager.cpp`(`unloadAll` から同じ)、`CMakeLists.txt`

### やらないこと

- ループする技、技の合成(上半身と下半身)、速さの倍率
- 箱の回転、球の当たり、1区間に箱を2つ以上(同じ `from`・`to` の区間を2つ書けば足りる)
- 当たった後の処理(ダメージ・ノックバック・無敵で捨てる)。`MotionHitEvent` を受けた `game/` が書く
- 先行入力・キャンセルの決まり。`game/` が `inMotionWindow` を見て `playMotion` を呼ぶ
- エディタでの区間の編集画面(JSON を手で書く)
- コマ送りの JSON(`AnimationClip`)を外で直した時の読み直し。今も読み直さない既存の動きで、ここでは変えない(読み直すのは技の JSON だけ)
- 巻き戻しをまたいで Entity の順を完全に同じにすること。状態の JSON は同じプレハブの配置の仲間をまとめて書くので、消した番号を使い回して仲間の番号が離れた後に巻き戻すと、仲間でない Entity との前後が入れ替わることがある。`CollisionSystem` のイベントと同じ今の限界で、段階1では直さない(頭から流す再現テストには関係しない)

### 検証要項

- 検証: hit が 8〜11 の技を出す → 7フレーム目は当たらず、8フレーム目に1回だけ当たる
- 検証: 当たりが続く4フレームの間、同じ的に2回目は当たらない
- 検証: 同じ `name` の区間を2つ(8〜9 と 14〜15)書く → 同じ的に2回当たる
- 検証: 技の途中へ巻き戻して流し直す → 当たるフレームが同じ
- 検証: `flipX` を true にする → 箱が `mirrorX` を軸に返り、反対側の的に当たる
- 検証: `paused` を true にして3歩 → `frame` も絵も進まない
- 検証: 60fps の絵の技を 600 フレーム流す → 毎歩、絵のコマがフレーム番号と同じ(64フレーム目でずれない)
- 検証: `frames` が 32 の技が終わった次の歩に押す → 新しい技の 1 フレーム目は、前の技の 32 フレーム目から数えて 2 歩後
- 検証: `cancel` が 22〜32 の技の 32 フレーム目に次の技を出す → 次の歩が新しい技の 1 フレーム目(空の歩が挟まらない)
- 検証: hit の区間の中で `playMotion` で別の技に替える → `EXIT` も `END` も出ず、次に `MotionSystem` が動いた時に新しい技の `START` が出て(`MotionSystem` より前の System から呼べば同じ歩、後ろから呼べば次の歩)、`inMotionWindow(…, "hit")` は false
- 検証: 1フレーム目から当たる区間の技を、当てた直後に出し直す → もう一度当たる
- 検証: `from` が `to` より後・`frames` を超える区間・知らない項目・`box` があって `tag` が無い・`box` の幅が -10・`box` の高さが 0・`box` の数が3つ → ファイル名つきのエラー
- 検証: 1つの箱が的2体に重なる → `MotionHitEvent` が相手の Entity の順に2つ出る。的より前に作った Entity を1体消してから(`ComponentArray` の並びを変えてから)出しても、技の途中へ巻き戻して流し直しても、同じ順
- 検証: `Motion` を持つ2体が同じ歩に技を出す → `MotionEvent` の `START` が Entity の順に並ぶ
- 検証: `queryBox` を `ignore` なしで呼ぶ → World が最初に作った Entity(`{0,0}`)も結果に入る。`ignore` に渡した Entity は入らない
- 検証: 的(箱の厚さ 0)の `Transform` の z を 5 にする(技を出す側は 0)→ 当たらない。同じ z に戻す → 当たる
- 検証: `SceneEditor` を止めている間に技の JSON の `from` を 8 から 10 に書き換え、`checkFiles` の後に再生 → 8フレーム目は当たらず、10フレーム目に当たる
- 検証: `project.json` の `tags` の並びを入れ替えて `checkFiles` の後に再生 → 箱は名前どおりのタグの相手に当たる
- 検証: 読めない JSON の技を `playMotion` → 流れず、`isMotionFinished` は true のまま
- 検証: 流している技の JSON を読めない中身にして `MotionClip::clearCache()` → 次の歩で `motion` が空・`frame` が 0 になり、`END` は出ず、`isMotionFinished` が true
- 検証: `Motion` を持つ Entity が無い既存のシーン → 状態の JSON が変わらない(`tools/verify.sh` が基準の更新なしで通る)
- 検証: `GomiEngine/` を「無敵・受け流し・周回」で grep → 出てこない(コメントも含む)
- 検証: `samples/MotionTrial` を消した後、リポジトリの頭の `recording.json` が指す走りのファイルが全部ある

### 試作(game/ だけ)で確かめたこと

0.2.2 のエンジンを変えずに `samples/MotionTrial` で作り、テストと再現テスト2本で確かめた(数字は知見DBの「G.O.M.Iのモーションをgameだけで試作して分かったこと」)。`MotionSystem` がエンジンに入ったら `samples/MotionTrial` ごと消す。リポジトリの頭の `recording.json` は走り3本とも `samples/MotionTrial/tests/recordings/` を指しているので、同じ時に見本(`samples/Demo`)の走りへ書き換える(指す走りが無くなるなら `recording.json` も消す)。

- JSON の 8〜11 と当たりの出たフレームが一致した。7フレーム目は当たらず、8フレーム目に1回、同じ名前の区間2つなら2回
- 当て済みの相手を System の `runState` に持つ形で、1〜14フレーム目のどこへ巻き戻しても、その後の状態が全部同じ。`runState` を捨てて戻すと2回当たるので、`runState` は要る
- `SpriteAnimation` の `time` は `(frame - 1) / 60` だと1コマずれる絵がある → 上の5の形に直した
- 向きは `Motion.flipX` と `Renderer.flipX` の2か所に書く。ゲームの関数1つで2行なので、エンジンでまとめない。`Renderer.flipX` は絵をその場で返すので、体がコマの真ん中に無い絵は体ごとずれる(絵を真ん中に描く)
- 技の終わりの空の1歩と、途中で替えた時に `EXIT` が出ないことが分かった → 上の「技の終わりと切り替え」に仕様として書いた

## 段階1-3 Resource の個別リセットとセーブ

### 個別リセット

```cpp
// GomiEngine/ResourceRegistry.h(ResourceStore)
/// name の型だけ assets/resources.json の初期値(書いていない項目は既定値)に戻す。他の型は変えない。
/// 知らない名前・resources.json の間違いはファイル名つきの例外(その時は値を変えない)
void resetToInitial(std::string_view name);
template <typename T> void resetToInitial();
/// 全部を resources.json の初期値にしてから、saved({ 名前: { 項目: 値 } })のうち今も登録されている名前・項目だけ上書きする。
/// saved の知らない名前・項目と、形の合わない項目は飛ばす(その項目は初期値のまま)。
/// resources.json の間違いはファイル名つきの例外(その時は値を変えない)。SaveData::load が使う
void resetToInitialWith(const Json& saved);

// ResourceInfo に足す(add<T> が入れる)
/// src の中身を dst へ移す(*dst = std::move(*src))。dst の場所は変わらない
std::function<void(void* dst, void* src)> assign;
```

ゲームは「周回で消える型」と「貫通する型」に分けて登録し、周回の頭で消える方だけ `world.getResources().resetToInitial<T>()` で戻す。どちらの型かの印はエンジンに持たない(どれを戻すかはゲームが呼んで決める)。

**後から足す Resource の項目は `omitDefault()` を付ける**(Component と同じ決まり)。Resource の型を1つ登録するだけで、その型を使わないシーンの確認点の状態の JSON にも型が増え、同じプロジェクトの既存の再現テストの基準が全部変わるため。

```cpp
// GomiEngine/ResourceRegistry.h(ResourceStore)
/// 確認点の状態の JSON 用。save() と同じ形だが、omitDefault() の項目が resources.json の初期値
/// (書いていない項目は既定値)のままなら書かず、1つも項目が残らない型は型ごと書かない
Json saveForCheckpoint();
```

- 印は今ある `FieldBuilder::omitDefault()`(`FieldInfo::omitDefault`)をそのまま使う。Resource 用の新しい印は足さない
- 比べる相手は型の既定値ではなく `resources.json` の初期値(`buildInitial()`)。初期値を `resources.json` で直しても(見本の HP など)、その型を使わないシーンの基準が変わらないようにするため。比べるのは項目を JSON にした値どうし
- 使うのは確認点の状態の JSON を作る2か所(`Game.cpp`・`Editor/EditorApp.cpp` の `checkpointState` に渡す所)だけ。確認点は比べるだけで読み戻さないので、書かない=初期値のまま、で情報は減らない(初期値から動いた歩では書かれ、基準と違えば差になる)
- `save()` は今のまま全部書く。セーブのファイル・エディタの巻き戻し(`playState`)・元に戻す・ゲームのコードの差し替えは `save()` を使う(読み戻すので、落とすと初期値を直した時に値が変わる)
- `resources.json` が読めない時は例外にせず全部書く(基準との差として見える側に倒す)
- `omitDefault()` の無い項目は今までどおりいつも書く(`PlayerStatus` など既存の型の状態の JSON は変わらない)

**実体は作り替えず、中身だけ書き換える**。ゲームの System は `auto& s = world.resource<LoopState>()` を持ったまま、その途中でリセットやロードを呼ぶ。実体を作り替えると `s` が解放済みのメモリを指すため。

- 手順は3つとも同じ。別の所に既定値の実体を作る → そこへ `resources.json` の初期値(と、ロードならセーブの値)を入れる → 間違いが無ければ、今の実体へ `ResourceInfo::assign` で中身を移す。間違いがあれば例外を出し、今の実体には触らない
- この形にするのは、新しい `resetToInitial(name)`・`resetToInitialWith` と、今ある `reset`(全部を戻す `resetToInitial()` と、エディタの巻き戻し `restorePlayState` が使う)。`reset` もゲームが System の途中で呼べるため。戻った値は今と同じで、変わるのは参照が生きたままになることだけ
- `restore` と `clear` は今のまま実体を作り替える・消す。呼ぶのはエディタだけで(■ 停止・元に戻す/やり直し・ゲームのコードの差し替え)、歩と歩の間にしか呼ばれない。だから決まりは「Resource の参照を歩をまたいで持たない(System のメンバーに覚えない)。歩の中では持ったままでよい」
- `resetToInitialWith` が項目を飛ばす時は、読む前の値(初期値)を取っておき、読めなかった項目にはそれを書き戻す(途中まで読んだ値を残さない)。`restore` をそのまま呼ぶと先に全部が型の既定値になり `resources.json` の初期値が消えるので、`restore` は使わない
- Resource の型は代入で移せること(`add<T>` で `assign` を作るので、移せない型はコンパイルで分かる)

### セーブ

```cpp
// GomiEngine/SaveData.h(Project と同じく DLL をまたいで1つ)
enum class SaveLoadResult { Loaded, None, Broken };
class SaveData
{
public:
	static SaveData& getInstance();
	/// 全部の Resource を slot に書く。書けなければ false(元のファイルは残る)
	bool save(ResourceStore& resources, const std::string& slot = "save");
	/// resources.json の初期値にしてから、セーブにある名前・項目だけ上書きする(Resource の実体は作り替えない)。
	/// None: ファイルが無い。Broken: 読めない・形が違う(どちらも初期値になる)。
	/// resources.json の間違いはファイル名つきの例外(値は変えず、セーブのファイルにも触らない)
	SaveLoadResult load(ResourceStore& resources, const std::string& slot = "save");
	bool exists(const std::string& slot = "save") const;
	/// slot を消す(はじめから)。壊れていて名前を変えられていないファイルは、消さずに名前を変えて残す
	void erase(const std::string& slot = "save");
	/// 置き場を変える(テスト・--save-dir)
	void setDir(const std::filesystem::path& dir);
	/// true の間は save・load・exists・erase の4つともファイルに触らず、メモリの中だけで動く(記録と再現テストの間)。
	/// 切り替えた時(true→false も false→true も)にメモリの中身を空にする。同じ値を渡した時は何もしない
	void setMemoryOnly(bool on);
	bool isMemoryOnly() const;
	/// メモリの中身を空にする(セーブが1つも無い状態。再現テストを1本始めるたび)
	void clearMemory();
	/// メモリの中身を取り出す・戻す({ slot: ファイルと同じ形 })。ファイルには触らない(エディタの巻き戻し)
	Json memoryState() const;
	void restoreMemoryState(const Json& state);
};
```

ファイルの形(`<置き場>/<slot>.json`):

```json
{ "format": 1, "engine": "0.3.0", "resources": { "LoopState": { "day": 12 }, "Persist": { "flowers": [] } } }
```

置き場と名前

- 置き場: `%LOCALAPPDATA%/GOMI/<project.json の name。無ければプロジェクトのフォルダ名>/`。`--save-dir <フォルダ>` で変えられる
- `name` が無い時はフォルダ名を使うので、フォルダを置き直すとセーブが無いことになり、同じフォルダ名の別のゲームと混ざる。だから置き場を最初に決めた時に、`name` が無ければログに1回だけ知らせる(「project.json に name が無いので、セーブの置き場にフォルダ名を使う」)。エラーにはしない(`name` の無い今のプロジェクトがそのまま動くように)。見本 `samples/Demo/project.json` には `name` を書かない。`tools/release.sh` が見本をそのままひな形にコピーし、ランチャーの `createProject` は `engine` しか書き換えないので、見本に `name` を書くと、ひな形から作ったゲームが全部同じ置き場になるため(書かなければ、ランチャーで付けたフォルダ名がゲームごとの置き場になる)。ランチャーの複製(`duplicateProject`)は `project.json` をそのまま写すので、`name` を書いたプロジェクトの複製は元とセーブを共有する(分けたい時は複製の `name` を変える。ランチャーは変えない)
- `name` はフォルダの名前になるので、次のどれかなら `Project` が読んだ時に `project.json: name: 理由` の例外にする(起動の時に分かる): 文字列でない・空・64文字より長い・`\ / : * ? " < > |` か制御文字を含む・頭か末尾が空白か `.`・`.` と `..`・Windows の予約の名前(`CON`・`NUL`・`COM1` など)。日本語の名前は使える。`name` は UTF-8 として扱い、パスにする時は `AssetDatabase.cpp` と同じく `std::filesystem::path(std::u8string(...))` で作る(`std::filesystem::path(std::string)` は Windows の ANSI のコードページで読まれる。今の exe は `GomiEngine/utf8.manifest` でそのコードページを UTF-8 にしているので化けないが、マニフェストに頼らない既存の書き方に揃える。`u8path` は C++20 で非推奨)。`--save-dir` の値も UTF-8 で同じに作る
- `slot` に使える字は英数字と `_`・`-`、1〜64文字。それ以外を渡したら4つの関数とも `std::invalid_argument`(コードの間違いなので、黙って別の名前にしない)。メモリだけの間も同じ

書く・読む

- 書く時は `<slot>.json.tmp` に書いてから入れ替える(途中で切れても元のファイルが残る)
- 読めない・`format` が知っている番号より大きい時は `Broken` を返し、ファイルの名前を変えて残す(次のセーブで上書きしない)。名前は `<slot>.broken.json`。既にあれば上書きせず `<slot>.broken.2.json`・`.3`…と空いている番号にする(99 まで埋まっていたら 99 を上書き)
- 名前を変えられなかった時(他のプログラムが開いている等)も `Broken` を返し、その slot を「壊れたファイルが残っている」と覚える。覚えている間の `save` は、先にもう一度名前を変えてみて、それでも変えられなければ書かずに false を返す(壊れたファイルを上書きしない)。覚えはプロセスの中だけ(起動し直した後は `load` が先に呼ばれて、また覚える)
- 項目が増えた・減った・型が変わった時は、合う項目だけ戻す。無い項目・合わない項目は `resources.json` の初期値(`ResourceStore::resetToInitialWith`)
- `resources.json` 自体に間違いがある時の `load` は、`resetToInitial` と同じファイル名つきの例外。セーブが壊れているのではないので、`Broken` にはせず、セーブのファイルの名前も変えない(本体は起動の時の `resetToInitial()` で同じ例外が先に出る)
- 古い `AppData.cpp` の `getSavePath`(`GomiShooting/save.bin` 固定・未使用)は `SaveData` に置き換えて消す

メモリだけの間(記録と再現テスト)

- `setMemoryOnly(true)` の間は `save`・`load`・`exists`・`erase` の4つとも本物のファイルを見ない・触らない。始めはセーブが1つも無い状態で(本物のセーブがあっても `exists` は false・`load` は `None`)、その中で `save` した分は `load`・`exists` で見え、`erase` で消える。再現テストの中で「はじめから」を選んでも本物のセーブは消えない
- 本体: `--record` か `--replay` がある時、最初のシーンを読む前に `setMemoryOnly(true)`。終わりまでそのまま(1回の起動で流す記録は1本)
- エディタ: ● 記録の間と、再現テスト(流す・基準を作り直す・全部流す)の間。普通の ▶ 再生は本物のファイルを読み書きする(ゲームと同じに、前に遊んだセーブから試せるように)
  - 始める時: `startRecording`・`startReplay` が、シーンを読み直す `editor->open()` の前に `setMemoryOnly(true)` と `clearMemory()` を呼ぶ(前の再生を `editor->stop()` で止めた後)。`play()` の直前では遅い。`open` が World を作り直して全部の System の `initialize` を動かすので、そこで `exists`・`load` を呼ぶゲーム(タイトルの「つづきから」)が本物のセーブを見てしまい、本体(最初のシーンを読む前)と結果が食い違うため。Resource も `open` の前に `resources.json` の値へ戻す(`loadResources`)。止めている間に開いた時の `initialize` が本物のセーブを `load` していると、その値が残っていて、本体(起動の時に `resetToInitial()`)と違う値から始まるため。続けて何本も流す時も、最初から流し直す時も `startReplay` を通るので、1本ごとに空から始まる
  - 終える時: 再生そのものを止めた時に `setMemoryOnly(false)`。記録は `finishRecording`、再現テストは `afterReplayFrame` が「再生が止まった」と見て `replayRun` を捨てる所。始められずに戻る所(`startRecording`・`startReplay` の `open` の失敗、`startReplay` の記録の読み込みの失敗)でも false に戻す。再現テストが最後のフレームまで流れた後は一時停止しているだけで、`▶ 再開` で続きを動かせるので、そこではまだ戻さない
  - 巻き戻し: `SceneEditor::playState()` に `"saves": SaveData::memoryState()` を足し、`restorePlayState` が `restoreMemoryState` で戻す(キーが無い状態は空として戻す)。60フレームごとの覚えにメモリのセーブも入るので、300フレーム目で `save` する記録を100フレーム目へ戻して流し直しても、それより前の `load` は未来のセーブを見ない。World の作り直しで `initialize` が動いて `load`・`save` することがあるので、Resource とメモリのセーブは作り直しの前と後の2回戻す。確認点の状態の JSON(`checkpointState`)には入れない(既存の基準を変えないため)

### 触るファイル

- 足す: `GomiEngine/SaveData.h`・`SaveData.cpp`、`tests/SaveDataTest.cpp`
- 変える: `GomiEngine/ResourceRegistry.h`・`.cpp`(個別リセット・`resetToInitialWith`・`ResourceInfo::assign`・`reset` を中身の書き換えにする・`saveForCheckpoint`)、`Game.cpp`・`DebugOptions.h`・`.cpp`(`--save-dir` の値を持ち `setDir` へ渡す、`--record`・`--replay` で `setMemoryOnly`)、`Editor/EditorApp.cpp`(起動の時に `--save-dir` を `setDir` へ渡す、記録と再現テストで `setMemoryOnly`・`clearMemory`)、`GomiEngine/SceneEditor.cpp`(`playState`・`restorePlayState` にメモリのセーブ)、`Project.h`・`Project.cpp`(`project.json` の `name` を確かめて返す口。今は読む所が無い)、`tests/GameModuleTest.cpp`・`tests/EditorTest.cpp`(検証)、`CMakeLists.txt`
- 消す: `GomiEngine/AppData.h`・`AppData.cpp`

### やらないこと

- シーンの中の Entity のセーブ(残したい物は Resource に書き、シーンの頭で置き直す)
- いつ書くか・セーブの数・自動セーブ(ゲームが `save` を呼ぶ時と `slot` の名前で決める)
- 暗号化・改ざんの検出・クラウド
- 一部の型だけ書く口(全部書く。読む側で要らない型をリセットすれば足りる)
- エディタの普通の ▶ 再生でセーブを分けること(本物を読み書きする。分けたい時は `--save-dir`)
- `name` を後から変えた時のセーブの引っ越し

### 検証要項

- 検証: 周回で消える型だけ戻す → その型は `resources.json` の値、貫通する型はそのまま
- 検証: 全部の項目が `omitDefault()` の型が `resources.json` の初期値のまま → `saveForCheckpoint()` にその型が無い。1項目を変える → その型がその項目だけで出る。`save()` はどちらの時も全項目を書く
- 検証: `resources.json` に初期値を書いた `omitDefault()` の項目がその値のまま → `saveForCheckpoint()` に出ない(型の既定値とは違っていても)
- 検証: `omitDefault()` の無い項目だけの型 → `saveForCheckpoint()` と `save()` が同じ
- 検証: `resources.json` に間違いがある時に個別リセット → ファイル名つきの例外で、値は変わらない
- 検証: `auto& s = resources.get<T>()` を持ったまま `resetToInitial<T>()` → `&resources.get<T>()` が `&s` と同じで、`s` が初期値になっている(全部を戻す `reset` と `SaveData::load` の後も同じ)
- 検証: 花を2つ残してセーブ → 起動し直して読む → 同じ場所に2つ
- 検証: 途中で切れたセーブを読む → `Broken` が返り、初期値で始まり、落ちない。`<slot>.broken.json` が残る
- 検証: `<slot>.broken.json` が既にある時にもう一度壊れたセーブを読む → 前の `.broken.json` は中身がそのままで、`<slot>.broken.2.json` ができる
- 検証: 壊れたセーブの名前を変えられない時(テストでファイルを開いたままにする) → `load` は `Broken`、続く `save` は false で、壊れたファイルの中身はそのまま
- 検証: `format` が 2 のファイルを読む → `Broken`
- 検証: 項目を1つ足した型で古いセーブを読む → 足した項目は `resources.json` の値、他はセーブの値
- 検証: 型が合わない項目(数の所に文字列)があるセーブを読む → その項目だけ `resources.json` の値、他はセーブの値で、`Loaded`
- 検証: `resources.json` に間違いがある時に `load` → ファイル名つきの例外で、値は変わらず、セーブのファイルは名前も中身もそのまま
- 検証: `slot` に `../x` を渡す → `save`・`load`・`exists`・`erase` とも `std::invalid_argument`
- 検証: `project.json` の `name` が `../x`・`A:B`・空 → 読んだ時に `project.json: name` の例外。`name` が日本語 → その名前のフォルダにセーブができる
- 検証: 再生の前後でセーブのフォルダの中身が同じ(再生の中で `save` を呼んでも)
- 検証: 再生の中で `save` → `load` → 値が戻る
- 検証: 本物のセーブがある状態でメモリだけにする → `exists` は false・`load` は `None`。その中で `save` → `erase` → `exists` は false で、本物のファイルは中身がそのまま
- 検証: メモリだけの間に `save` → `memoryState()` を取る → もう一度 `save`(別の値) → `restoreMemoryState` → `load` で最初の値が戻る
- 検証: メモリだけの間に `save` → `clearMemory()` → `exists` が false。`setMemoryOnly(false)` → `isMemoryOnly()` が false で、もう一度 `setMemoryOnly(true)` にしても `exists` は false
- 検証(`tests/EditorTest.cpp`): `setMemoryOnly(true)` にしてから再生し、`playState()` を取る → `save` → `restorePlayState` → `exists` が false(巻き戻すとメモリのセーブも戻る)
- 検証(エディタの画面。`EditorApp` は `GomiEditor.exe` にしか入っていないので、`GOMI_HIDDEN=1` の `GomiEditor.exe` を `--command` の `replay.run` で動かす): 最初のシーンの `initialize` で `exists` を見て、途中で `save` する見本の記録を、セーブを1つ置いたフォルダを `--save-dir` に渡して流す → 基準と一致し(本体の `--replay` と同じ結果)、フォルダの中身が流す前と同じ
- 検証: ひな形(`samples/Demo`)の `project.json` に `name` が無い(ランチャーで作った2つのプロジェクトのセーブの置き場が別のフォルダ名になる)

## 段階2・段階3(形の案と段階1との境目)

ここから下は案で、検証要項はまだ無い。それぞれの段階の経緯ノートの頭で、この案を元に形を決めて検証要項を書く。段階1を実装する時は「段階1との境目」だけを守ればよい。

### 段階1で先に守ること(後の段階が段階1を変えずに済むように)

- `parseFrameWindows` は `name`・`from`・`to` だけを読んで確かめる。それ以外の項目(モーションの `box`・`tag`、演出の `action`)が知っている項目かは、呼んだ側(`MotionClip`・段階2の `SequenceClip`)が確かめる
- `MotionSystem` の1歩の手順3〜6(区間の出入り・絵・当たり)は、「前の歩の名前とフレーム」と「今の歩の名前とフレーム」を受け取る関数1つにまとめる。段階3の相方が、自分で進めずに親から写したフレームで同じ手順を通すため
- 後から Component に足す項目は `omitDefault()` を付ける(使わないシーンの状態の JSON と再現テストの基準を変えないため)
- 入力は `InputState` の `key`・`deltakey` のまま渡す。段階3のゲームパッドはここにボタンを足すだけなので、固定ステップの `carryToNextStep` と記録の形は変えない

### 段階2-1 演出(時間で進むシーケンスと、入力を受ける区間)

形の案: `assets/sequences/<名前>.json`

```json
{
  "frames": 600,
  "cues": [
    { "frame": 1, "name": "king_enter" },
    { "frame": 240, "name": "crown_up" }
  ],
  "windows": [
    { "name": "can_slash", "from": 240, "to": 300, "action": "ATTACK" }
  ]
}
```

| 項目 | 意味 |
|---|---|
| `frames` | 全体のフレーム数。モーションと同じく 1 から `frames` まで |
| `cues[].frame`・`name` | そのフレームになった歩に、名前つきの合図を1回出す。何をするか(誰かに技を出させる・文字を出す・BGM を替える)は `game/` が名前を見て書く |
| `windows[]` | モーションと同じ `name`・`from`・`to`(`FrameWindows.h` を共有)。`box`・`tag` は書けない |
| `windows[].action` | 任意。`ActionID` の名前。区間の中でその操作が押された歩に、区間の名前つきの入力のイベントを出す(押すたびに出る。1回だけにするかは `game/`) |

- 状態は Component `Sequence`(`sequences`: 名前 → パス、`sequence`: 今流している名前、`frame`、`paused`)に持ち、`Motion` と同じく `runtime` で登録する。場面に1つ置く Entity に付ける。System の中に状態を持たないので巻き戻しで戻る
- 入口はモーションと同じ並びにする: `playSequence`・`stopSequence`・`inSequenceWindow`・`isSequenceFinished`、イベントは `SequenceEvent { self, sequence, name, phase }`(`START`・`CUE`・`ENTER`・`EXIT`・`INPUT`・`END`)。終わりの空の1歩と、途中で替えると `EXIT`・`END` が出ないことも同じ
- 分岐は JSON に書かない。`INPUT` を受けた `game/` が `playSequence` で別の演出に替える(「ムービー中に斬ると別の演出に変わる」は、演出の JSON 2本と `game/` の数行)
- 段階2の頭で決めること: `action` をどのキーで読むか。推す案は、`Sequence` に `PlayerControl.actions` と同じ形の表を持ち、段階3で入力の割り当ての表ができたらそちらを読む形に替える。表を持たない案(エンジンは区間を知らせるだけで、押されたかは `game/` が `inSequenceWindow` と入力で見る)も段階1のモーションの `cancel` と同じ書き方で成り立つので、見本を書く時に手数で比べる

段階1との境目:

- 共有するのは `FrameWindows.h` だけ。モーションのファイルに `cues`・`action` は足さず、演出のファイルに `box`・`tag` は足さない。演出の中で誰かが動く・当たるのは、合図を受けた `game/` がその Entity に `playMotion` する
- 演出のフレームは World の歩で数える(固定ステップの上に乗る)。押された入力は普通の入力として記録に入るので、再現テストは今の形のまま使える
- 演出の間に自機を動かさないのは `game/`(`isSequenceFinished` を見て入力を読まない)。エンジンは `PlayerControl` を止めない。World のポーズ(Esc)は System を全部止めるので演出も止まる
- 演出の途中はセーブに入らない(`Sequence` はシーンの中の Entity で、1-3 の「やらないこと」のまま)。どの演出を見たかを残すなら `game/` が Resource に書く
- やらない案: 合図に「誰に・どの技を」を書く項目(`game/` に同じ受け方を2本書いてから考える)、演出の入れ子、カメラ・フェードの専用の項目(合図で `game/` が書く)、エディタのタイムラインの画面

### 段階2-2 日本語の文字と文字の色

今は ASCII の96文字を `stbtt_BakeFontBitmap` で1枚に焼き、フォントは `C:/Windows/Fonts/segoeui.ttf` を実行時に読む(`GlDrawer.cpp`)。`layoutText` も ASCII だけ幅に数える。

形の案:

- フォントは `project.json` の `font`(`assets/` からのパス。例 `fonts/NotoSansJP-Regular.ttf`)で指す。書いていなければ今と同じ `segoeui.ttf`。どのフォントを同梱するかはユーザーが決める(段階2の前)
- 文字列は UTF-8 として1文字ずつ読む。ASCII は今の焼き方のまま描き、ASCII 以外の文字だけ、使われた時に大きさごとの2枚目のアトラスへ足す(`stb_truetype` は入っているので新しいライブラリは要らない)。既存の画面の基準を1ピクセルも変えないため
- `layoutText` は UTF-8 の1文字を単位にし、送り幅を引く関数の引数を文字コード(`char32_t`)にする。行は今と同じく `\n` で割る。幅で自動に折り返すことはしない(文のデータに `\n` を書く)
- 色は UI の Text に `"color": [r, g, b, a]`(省略は白=今と同じ)を足し、`TextRenderCommand` に色を渡す。文の途中で色を変える記法は作らない(色の違う所は Text を分ける)
- 1文字ずつ出す時のために、UTF-8 の文字列の頭から n 文字を返す関数を1つ置く(`game/` が `setText` に渡す)。速さ・音・送りの操作は `game/`

段階1との境目:

- 段階1の3機能のどれも使わず、どれも変えない。会話・日記の中身(誰が何を言うか・1周目は読めない)は `assets/` の JSON と Resource のフラグを `game/` が読む。エンジンに会話の仕組みは入れない
- 既存の再現テストの基準は変えない(ASCII の描き方と `layoutText` の ASCII の結果を変えない)。フォントを同梱しない見本(`samples/Demo`)は今のまま動く
- やらない案: 縦書き・ルビ・禁則・文の途中の色や大きさ・文字の縁取り

### 段階3-1 下から抜ける足場

形の案: `collision_rules.json` の `kind` に `ONE_WAY` を足す(`{ "a": "UNIT", "b": "PLATFORM", "kind": "ONE_WAY" }`)。

- 止めるのは重力の軸だけで、`Physics` を持つ側が重力の向きに動いていて、動く前は相手と重なっていなかった時だけ(上から乗る時)。横からと下からは止めない。乗っている間は `BLOCK` と同じく接地になる
- 乗った足場から降りる操作は `game/`。降りている間だけ立てる印(`Physics.ignoreOneWay`、`omitDefault()`)を1つ足し、立っている間は `ONE_WAY` の相手で止めない
- 坂はやらない(`BLOCK` が軸ごとに止める作りのままにする。地形は箱で置く)

段階1との境目: `CollisionKind` に値を足すだけで、`queryBox` は変えない。モーションが当たる相手のタグを決める所は TRIGGER のルールだけを見るまま(`ONE_WAY` の相手を拾わない)。`ONE_WAY` のルールが無いプロジェクトは動きが変わらない。

### 段階3-2 カメラの端と固定

形の案: シーンに1つ置く Component `CameraBounds`(`min`・`max`。画面に映してよい範囲の両端をワールドの座標で書く)。`CameraSystem` が `CameraFollow` で追った後に、画面がこの範囲から出ないように収める。

- 2D の `camera.position` はカメラの中心ではなく画面の左上(`CameraSystem.cpp` は「画面の左上を対象 + offset に合わせる」、`Renderer.cpp` は絵の位置から `camera.position` を引く)。だから収める時は画面の大きさで換算する: 各軸で `camera.position` を `min` 以上・`max − 画面の大きさ` 以下にする。範囲が画面より小さい軸は、範囲の真ん中が画面の真ん中に来る位置に固定する
- ボス部屋の固定は、`game/` が `CameraBounds` を画面と同じ大きさの範囲(部屋の両端)に書き換える。戻す時は元の数字を書く
- 揺れ・ゆっくり寄る動き・先読みは `game/`(`CameraSystem` の後に `world.getCamera().position` を書く)。2本目のゲームでも同じものを書いたらエンジンに上げるかを考える
- 画面の大きさ(今は UI が 800x600 前提)はユーザーが決めることのまま。範囲は映してよい場所そのもので書くので、画面の大きさが変わっても地形に合わせた数字は直さずに済む(画面の大きさを引くのは `CameraSystem`)

段階1との境目: 段階1の見本は1画面でカメラを動かさない。`CameraBounds` が無いシーンは今と同じ。

### 段階3-3 ゲームパッド

形の案: `InputKey` にパッドのボタンと十字・左スティックの4方向(`PAD_A`・`PAD_LEFT` など)を足し、`GlfwInput` が `glfwGetGamepadState`(今の GLFW 3.4 にある)で1つ目のパッドを読んで `key` に入れる。

- スティックは半分より倒したら押したとみなす(4方向のオン・オフだけ)。倒した量は渡さない
- `PlayerControl.actions` と段階2の演出の表は、1つの操作にキーを複数書けるようにする(`"ATTACK": ["KEY_J", "PAD_X"]`。今の1つだけの書き方も読める)
- 記録は `InputKey` の名前で押す・離すを書いているので、パッドの入力も今の形のまま記録・再生できる
- やらない案: 2つ目以降のパッド、振動、倒した量、遊ぶ人がキーを変える画面(割り当ての表を書き換える所までを `game/` の UI が呼べる口にするかは段階3の頭で決める)
- 最初から要るかはユーザーが決めることのまま(推す案は「要る」)

段階1との境目: `InputState` の形を変えないので、固定ステップ(2歩目以降は押した瞬間を消す)と記録・再生はそのまま効く。先行入力の長さは `game/`。

### 段階3-4 相方(親のモーションに同期する Entity・仕掛け)

形の案: Component `MotionSync`(`Motion` と一緒に付ける)。

```json
{ "MotionSync": { "parent": "Boss", "map": { "slam": "shockwave", "roar": "pillar_rise" } } }
```

- `parent` は親の `Name`。Entity の番号は保存し直すと変わるため。見つからない・同じ名前が2つある時は警告を1回出して同期しない
- 子は自分でフレームを進めない。`MotionSystem` は先に `MotionSync` の無い Entity を進め、その後で子に「親の今の技が `map` にあればその名前、フレームは親と同じ番号」を写してから、区間・絵・当たりを同じ手順で出す。親が止まる(`paused`)・替わる・巻き戻ると子も同じ歩でそうなる
- 親の技が `map` に無い間と、子の技の `frames` を親のフレームが超えた後は、子は何も流さない。遅らせて動かしたい時は、子のモーションの区間を後ろのフレームに書く(遅れの項目は作らない)
- 子の当たり(`MotionHitEvent`)の `self` は子。親と子のどちらの攻撃として扱うかは `game/`
- やらない案: 親より長く続く子、孫(子を親にする)、親が複数、位置の追従(位置は子の `Transform` のまま。親に付いて動かすなら `game/`)

段階1との境目: 段階1の `MotionSystem` の中に足す(別の System にすると順番を人が並べることになるため)。上の「段階1で先に守ること」の2つ目だけが段階1への注文で、`MotionSync` が無いシーンは動きも状態の JSON も変わらない。

### 段階3でやらないもの

- タイルマップ。地形は箱の Entity で置き、手間だと分かってから別に考える
