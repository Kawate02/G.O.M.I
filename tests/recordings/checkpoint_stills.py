"""録画用: 後から足した Resource(全部の項目が omitDefault)が、初期値のままの間は再現テストの基準に出ず、変わったら出ることを見せる
(recording.json の走りが使う)。

起動するたびに、50歩目にセーブするだけのゲーム tests/save_sample を build/ の下へ写し、build/Debug/GomiEngine.exe と GomiEditor.exe を
隠した窓(GOMI_HIDDEN=1)で動かす。後から足した Resource は Tally(saves=セーブした回数、goal=目標の数)。画面の字は、本体が書いた
確認点の状態の JSON・セーブのファイル・exe の出力をそのまま読んだもの。

  python tests/recordings/checkpoint_stills.py                窓で見せる(録画用)
  python tests/recordings/checkpoint_stills.py --check <dir>  窓を出さず、見せる絵を <dir> に PNG で書く
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from PIL import Image, ImageDraw

from editor_stills import EDITOR, ROOT, SIZE, font, run
from save_stills import ENGINE

DEMO = ROOT / "samples/Demo"
TALLY = "後から足した Resource: Tally\n  saves = セーブした回数(初期値 0)\n  goal = 目標の数(初期値 3)"


def lines_of(output):
    """exe の出力のうち再現テストの結果の行(結果の置き場のパスは落とす)"""
    return [re.sub(r", output in .*", ")", line.strip()) for line in output.splitlines() if re.search(r"frame \d|PASSED|FAILED", line)]


def call(*args):
    result = subprocess.run([str(a) for a in args], env={**os.environ, "GOMI_HIDDEN": "1"}, creationflags=subprocess.CREATE_NO_WINDOW,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=25)
    return result.stdout.decode("utf-8", "replace")


def pretty(value):
    return json.dumps(value, ensure_ascii=False, indent=2).splitlines()


def capture(folder):
    def demo(path):
        return lines_of(call(ENGINE, "--project", DEMO, "--no-wait", "--replay", path, "--replay-out", folder / f"out-{path.stem}"))[-1]

    # 見本の記録は、下の撮影と同時に流す
    with ThreadPoolExecutor(3) as pool:
        garden = pool.submit(capture_garden, folder)
        existing = list(pool.map(demo, sorted((DEMO / "tests/replays").glob("*.json"))))
        texts = {**garden.result(), "existing": existing}
    (folder / "texts.json").write_text(json.dumps(texts), "utf-8")


def capture_garden(folder):
    """tests/save_sample を写して動かす。返すのは画面に出す字"""
    sample = ROOT / "tests/save_sample"
    # 写す先は build/ の下(%TEMP% に置いた見本はエディタで開かない決まり)
    with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="checkpoint-") as work:
        project, saves = Path(work) / "project", Path(work) / "saves"
        for name in ("assets", "game", "build/bin"):
            shutil.copytree(sample / name, project / name)
        shutil.copy(sample / "project.json", project)
        initial = project / "assets/resources.json"
        common = ["--project", project, "--save-dir", saves]
        record = project / "tests/replays/garden.json"
        record.parent.mkdir(parents=True)
        # 普通に遊んでセーブのファイルを作る → 記録 → 確認点を2つにして基準を作る
        call(ENGINE, *common, "--frames", "60", "--no-wait")
        save = json.loads((saves / "save.json").read_text("utf-8"))["resources"]
        call(ENGINE, *common, "--frames", "60", "--no-wait", "--record", record)
        replay = json.loads(record.read_text("utf-8"))
        replay["checkpoints"] = [30, 60]
        record.write_text(json.dumps(replay), "utf-8")
        shots = [arg for frame in (30, 60) for arg in ("--screenshot", f"{frame}:{folder / f'{frame}.png'}")]
        call(ENGINE, *common, "--no-wait", "--replay", record, "--replay-update", *shots)
        states = {frame: json.loads((record.parent / f"garden/{frame:05}.json").read_text("utf-8"))["resources"] for frame in (30, 60)}

        def check(resources):
            initial.write_text(json.dumps(resources), "utf-8")
            return pretty(resources) + ["", *lines_of(call(ENGINE, *common, "--no-wait", "--replay", record, "--replay-out", Path(work) / "out"))]

        first = json.loads(initial.read_text("utf-8"))
        # エディタは初期値を変える前に流す
        editor = lines_of(call(EDITOR, *common, "--world", "Garden", "--frames", "100", "--command", "5:replay.run=garden"))
        goal = check({**first, "Tally": {"goal": 8}})
        counted = check({**first, "Tally": {"goal": 3, "saves": 1}})

    return {"before": pretty(states[30]), "after": pretty(states[60]), "save": pretty(save), "editor": editor, "goal": goal, "counted": counted}


def compose(folder):
    texts = json.loads((folder / "texts.json").read_text("utf-8"))
    # (見出し, [(欄の見出し, 絵の名前か字の一覧), ...])
    pages = [
        ("30フレーム目: Tally は初期値のまま → 基準に出ない", [("ゲームの画面(花1つ)", "30.png"), ("基準の JSON の resources", texts["before"])]),
        ("60フレーム目: セーブして saves が 1 → それだけ出る", [("ゲームの画面(花2つ)", "60.png"), ("基準の JSON の resources", texts["after"])]),
        ("同じ時のセーブのファイル: goal も含めて全部書く", [("基準の JSON の resources", texts["after"]), ("セーブのファイルの resources", texts["save"])]),
        ("同じ基準をエディタで流す・初期値の goal を 8 に変えて流す", [("エディタの再現テストの結果", texts["editor"]), ("resources.json と結果(基準は前のまま)", texts["goal"])]),
        ("saves を 1 から始めると、60で基準と違うと分かる", [("resources.json と結果(基準は前のまま)", texts["counted"])]),
        (f"見本の再現テスト{len(texts['existing'])}本: 基準を変えずに一致", [("本体の出力", texts["existing"])]),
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
                draw.multiline_text((x, 620), TALLY, font=font(24), fill=(200, 200, 200), spacing=8)
                continue
            size = 22 if len(body) > 20 else 26
            for row, line in enumerate(body):
                color = (255, 110, 110) if "DIFFERS" in line or "FAILED" in line else (130, 230, 130) if line.endswith(" ok") or "PASSED" in line else (255, 255, 255)
                draw.text((x, 130 + row * (size + 7)), line, font=font(size), fill=color)
        images.append(page)
    return images


if __name__ == "__main__":
    run(capture, compose, "G.O.M.I 確認点の状態と後から足した Resource", sys.argv[1:])
