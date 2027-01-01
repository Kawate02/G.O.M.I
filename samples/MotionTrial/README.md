# MotionTrial — モーションの試作

`docs/loop-action.md` の段階1-2(技のフレーム・区間・当たりを JSON に書く)を `game/` で作ったもの。技の JSON の読み込み・`queryBox`・イベントはエンジンに入ったのでそれを使い、技を進める所(`MotionSystem`)だけが試作のまま。エンジンに `MotionSystem` が入ったらこのフォルダごと消す。

- 作ってテストを流す: `samples/MotionTrial/build.sh`(先に本体の Debug ビルドが要る)
- 再現テスト: `build/Debug` で `GomiEngine.exe --project ../../samples/MotionTrial --replay ../../samples/MotionTrial/tests/replays/slash.json --no-wait`
- 操作: J 技(当たり 8〜11)・K 2段(8〜9、14〜15)・A/D 向き。技の数字は `assets/motions/`
- `tests/recordings/` は録画用のゆっくりした手順。ルートの `recording.json` が使う
