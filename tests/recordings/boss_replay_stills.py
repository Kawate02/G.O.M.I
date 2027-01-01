"""録画用: 見本のボス戦の記録 boss.json を、本体で2回・エディタで1回流して、毎回同じ勝ち負けになることを見せる(recording.json の走りが使う)。

起動するたびに build/Debug の GomiEngine.exe・GomiEditor.exe を隠した窓(GOMI_HIDDEN=1)で動かす。置き場には LOOP 7 のセーブを
1つ置いておく(再現テストはこれを見ない・変えない)。画面の字は、exe の出力・最後の確認点の状態の JSON・置き場のファイルをそのまま読んだもの。

  python tests/recordings/boss_replay_stills.py                窓で見せる(録画用)
  python tests/recordings/boss_replay_stills.py --check <dir>  窓を出さず、見せる絵を <dir> に PNG で書く
"""
import json
import shutil
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from PIL import Image, ImageDraw

from checkpoint_stills import DEMO, call, lines_of
from editor_stills import EDITOR, ROOT, SIZE, font, run
from save_stills import ENGINE

SAVE = '{ "format": 1, "engine": "0.2.2", "resources": { "BossLoop": { "loop": 7 } } }'


def result_of(state):
    boss = next(e["components"]["Boss"] for e in state["world"]["entities"] if "Boss" in e["components"])
    return [f"最後({state['frame']}フレーム目)の状態の JSON", f"  周回: {state['resources']['BossLoop']['loop']}", f"  受け流し: {state['resources']['BossRun']['parries']}",
            f"  ボスの HP: {boss['hp']}", "  → " + ("ボスを倒した" if boss["hp"] == 0 else "まだ倒していない")]


def capture(folder):
    saves, record = folder / "saves", DEMO / "tests/replays/boss.json"
    saves.mkdir()
    (saves / "save.json").write_text(SAVE, "utf-8")
    length = json.loads(record.read_text("utf-8"))["length"]
    common = ["--save-dir", saves, "--no-wait"]

    def engine(i):
        out = folder / f"out{i}"
        lines = lines_of(call(ENGINE, "--project", DEMO, *common, "--replay", record, "--replay-out", out))
        state = json.loads(next(out.rglob(f"{length:05}.json")).read_text("utf-8"))
        shutil.copy(next(p for p in out.rglob(f"{length:05}.png")), folder / f"end{i}.png")
        return lines + ["", *result_of(state)]

    def editor():
        # 写す先は build/ の下(%TEMP% に置いた見本はエディタで開かない決まり)
        with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="boss-replay-") as work:
            project = Path(work) / "project"
            for name in ("assets", "game", "tests", "build/bin"):
                shutil.copytree(DEMO / name, project / name)
            shutil.copy(DEMO / "project.json", project)
            return lines_of(call(EDITOR, "--project", project, "--save-dir", saves, "--world", "Boss", "--frames", "200",
                                 "--command", "5:replay.run=boss", "--command", f"8:replay.seek={length}"))

    def other(path):
        return lines_of(call(ENGINE, "--project", DEMO, *common, "--replay", path, "--replay-out", folder / f"out-{path.stem}"))[-1]

    with ThreadPoolExecutor(3) as pool:
        tasks = [pool.submit(engine, 1), pool.submit(engine, 2), pool.submit(editor)]
        others = list(pool.map(other, sorted(p for p in record.parent.glob("*.json") if p != record)))
        first, second, edited = [t.result() for t in tasks]
    files = [line for p in sorted(saves.iterdir()) for line in (p.name, "  " + ("流す前と同じ(LOOP 7)" if p.read_text("utf-8") == SAVE else "変わった"))]
    (folder / "texts.json").write_text(json.dumps([first, second, edited, files, others]), "utf-8")


def compose(folder):
    first, second, edited, files, others = json.loads((folder / "texts.json").read_text("utf-8"))
    pages = [
        ("同じ記録を流す 1回目", [("最後の画面", "end1.png"), ("本体の出力", first)]),
        ("同じ記録を流す 2回目: 同じ勝ち負け", [("最後の画面", "end2.png"), ("本体の出力", second)]),
        ("エディタで流しても同じ。本物のセーブは変わらない", [("エディタの出力", edited), ("セーブの置き場の中", files)]),
        (f"前からある再現テスト{len(others)}本: 基準を変えずに一致", [("本体の出力", others)]),
    ]
    images = []
    for i, (title, parts) in enumerate(pages, 1):
        page = Image.new("RGB", SIZE, (24, 24, 28))
        draw = ImageDraw.Draw(page)
        draw.text((120, 14), f"{i}/{len(pages)} {title}", font=font(34), fill=(255, 190, 90))
        for column, (label, body) in enumerate(parts):
            x = 20 + 640 * column
            draw.text((x, 84), label, font=font(26), fill=(200, 200, 200))
            if isinstance(body, str):
                shot = Image.open(folder / body).convert("RGB")
                page.paste(shot.resize((600, 600 * shot.height // shot.width), Image.LANCZOS), (x, 134))
                continue
            for row, line in enumerate(body):
                color = (255, 110, 110) if "DIFFERS" in line or "FAILED" in line else (130, 230, 130) if line.endswith(" ok") or "PASSED" in line else (255, 255, 255)
                draw.text((x, 134 + row * 36), line, font=font(26), fill=color)
        images.append(page)
    return images


if __name__ == "__main__":
    run(capture, compose, "G.O.M.I 見本のボス戦の再現テスト", sys.argv[1:])
