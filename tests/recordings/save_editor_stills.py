"""録画用: 本物のセーブがある時にエディタで再現テストを流し、途中でセーブして巻き戻した時にどうなるかを見せる(recording.json の走りが使う)。

起動するたびに、花を植えてセーブするだけのゲーム tests/save_sample を build/ の下へ写し、build/Debug/GomiEditor.exe を隠した窓
(GOMI_HIDDEN=1)で動かして撮る。数字と絵は全部エディタが出したもの。右下の字は、絵を1枚撮るたびにセーブの置き場(--save-dir)の
ファイルをその場で読んだもの。写した方は resources.json の age を -40 にして、花もセーブも40歩遅らせてある
(巻き戻し用の状態は60歩ごとに覚えるので、セーブする前の状態へ戻る所を見せるため)。

  python tests/recordings/save_editor_stills.py                窓で見せる(録画用)
  python tests/recordings/save_editor_stills.py --check <dir>  窓を出さず、見せる絵を <dir> に PNG で書く
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from PIL import Image, ImageDraw

from editor_stills import EDITOR, ROOT, SCENE, SIZE, font, run
from save_stills import ENGINE, listing

PANEL = (1228, 84, 1600, 404)   # Resource パネル
STATUS = (0, 879, 200, 899)     # 下の帯の左(再生中か・フレーム番号)
COMMANDS = [(10, "window.resources"), (40, "replay.run=garden"), (44, "play.pause"), (60, "play.pause"),
            (240, "replay.seek=75"), (280, "play.pause"), (400, "play.toggle")]
SHOTS = [
    (30, "本物のセーブ(5日目・花1つ)を読んだ値が残っている"),
    (55, "再現テストを始めた直後: 1日目・花なしに戻して始まる"),
    (230, "最後まで流した: 花2つ。途中でセーブした(黄色の印)"),
    (270, "75フレーム目へ巻き戻した: 花1つ、セーブも無くなる"),
    (390, "もう一度最後まで流した: また花2つ、セーブあり"),
    (420, "停止した: 置き場のセーブは最初のまま"),
]


def capture(folder):
    sample = ROOT / "tests/save_sample"
    # 写す先は build/ の下(%TEMP% に置いた見本はエディタで開かない決まり)
    with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="save-editor-") as work:
        project, saves = Path(work) / "project", Path(work) / "saves"
        for name in ("assets", "game", "build/bin"):
            shutil.copytree(sample / name, project / name)
        shutil.copy(sample / "project.json", project)
        (project / "assets/resources.json").write_text('{ "Garden": { "day": 1, "age": -40 } }', "utf-8")
        (project / "tests/replays").mkdir(parents=True)
        hidden = {"env": {**os.environ, "GOMI_HIDDEN": "1"}, "creationflags": subprocess.CREATE_NO_WINDOW,
                  "stdout": subprocess.DEVNULL, "stderr": subprocess.DEVNULL}
        common = ["--project", str(project), "--save-dir", str(saves)]
        record = str(project / "tests/replays/garden.json")
        subprocess.run([str(ENGINE), *common, "--frames", "130", "--no-wait", "--record", record], timeout=25, check=True, **hidden)
        saves.mkdir(exist_ok=True)
        garden = {"day": 5, "age": 100, "flowers": [[375, 150]]}
        (saves / "save.json").write_text(json.dumps({"format": 1, "engine": "0.2.2", "resources": {"Garden": garden}}), "utf-8")

        args = [str(EDITOR), *common, "--world", "Garden", "--frames", str(SHOTS[-1][0] + 5)]
        for frame, command in COMMANDS:
            args += ["--command", f"{frame}:{command}"]
        for frame, _ in SHOTS:
            args += ["--screenshot", f"{frame}:{folder / f'{frame}.png'}"]
        editor = subprocess.Popen(args, **hidden)
        waiting, limit = [frame for frame, _ in SHOTS], time.monotonic() + 25
        while waiting:
            over = editor.poll() is not None
            if (folder / f"{waiting[0]}.png").exists():
                (folder / f"{waiting.pop(0)}.txt").write_text("\n".join(listing(saves)), "utf-8")
            elif over or time.monotonic() > limit:
                editor.kill()
                raise RuntimeError(f"撮れなかった: {waiting}")
            else:
                time.sleep(0.005)
        if editor.wait(25) != 0:
            raise RuntimeError(f"エディタが失敗した: {editor.returncode}")


def compose(folder):
    pages = []
    for i, (frame, text) in enumerate(SHOTS, 1):
        shot = Image.open(folder / f"{frame}.png").convert("RGB")
        page = Image.new("RGB", SIZE, (24, 24, 28))
        page.paste(shot.crop(SCENE).resize((620, 461), Image.LANCZOS), (10, 140))
        page.paste(shot.crop(PANEL).resize((620, 533), Image.LANCZOS).crop((0, 0, 620, 400)), (645, 140))
        page.paste(shot.crop(STATUS).resize((620, 62), Image.LANCZOS), (10, 680))
        draw = ImageDraw.Draw(page)
        draw.text((120, 14), f"{i}/{len(SHOTS)} {text}", font=font(34), fill=(255, 190, 90))
        draw.text((10, 90), "ゲームの画面(白=花 右上の黄色=セーブあり)", font=font(26), fill=(200, 200, 200))
        draw.text((645, 90), "エディタの Resource パネル", font=font(26), fill=(200, 200, 200))
        draw.text((10, 635), "エディタの下の帯(フレーム番号)", font=font(26), fill=(200, 200, 200))
        draw.text((645, 560), "本物のセーブの置き場の中", font=font(26), fill=(200, 200, 200))
        draw.multiline_text((645, 605), (folder / f"{frame}.txt").read_text("utf-8"), font=font(28), fill=(255, 255, 255), spacing=10)
        pages.append(page)
    return pages


if __name__ == "__main__":
    run(capture, compose, "G.O.M.I エディタの再現テストとセーブ", sys.argv[1:])
