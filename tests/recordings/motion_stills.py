"""録画用: 技を1コマずつ進めた時の画面と、インスペクタの Motion の欄を拡大して見せる(recording.json の走りが使う)。

起動するたびに build/Debug/GomiEditor.exe を隠した窓(GOMI_HIDDEN=1)で動かして撮る。数字は全部エディタが出したもの。

  python tests/recordings/motion_stills.py                窓で見せる(録画用)
  python tests/recordings/motion_stills.py --check <dir>  窓を出さず、見せる絵を <dir> に PNG で書く
"""
import os
import subprocess
import sys

from PIL import Image, ImageDraw

from editor_stills import EDITOR, ROOT, SIZE, font, run

SCENE = (590, 310, 910, 450)        # 自機と2つの的が映る所
INSPECTOR = (1228, 370, 1590, 690)   # Motion の欄
# 他の欄をたたんで Motion の「実行時の値」まで見えるようにする(下の欄から順に)
CLOSE = [a for frame, y in ((6, 300), (10, 412), (14, 326)) for a in ("--click", f"{frame}:1249,{y}")]
# J で slash(当たりは 8〜11)を出し、7フレーム目で一時停止して1コマずつ送る
COMMANDS = [(30, "play.toggle"), (56, "play.pause")] + [(f, "play.step") for f in (80, 100, 105, 110, 130)]
SHOTS = [
    (25, "再生する前(「実行時の値」はたたまれている)"),
    (70, "J で技を出し、7フレーム目で一時停止"),
    (90, "1コマ送り: 8フレーム目。右の的が白く光る = 当たった"),
    (120, "あと3コマ: 11フレーム目(当たりの最後)"),
    (140, "1コマ送り: 12フレーム目。絵が青になり当たりが終わる"),
]


def capture(folder):
    args = [str(EDITOR), "--project", str(ROOT / "samples/MotionTrial"), "--world", "Motion", "--select", "0",
            *CLOSE, "--key", "50-54:J", "--frames", str(SHOTS[-1][0] + 5)]
    for frame, command in COMMANDS:
        args += ["--command", f"{frame}:{command}"]
    for frame, _ in SHOTS:
        args += ["--screenshot", f"{frame}:{folder / f'{frame}.png'}"]
    subprocess.run(args, env={**os.environ, "GOMI_HIDDEN": "1"}, creationflags=subprocess.CREATE_NO_WINDOW,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25, check=True)


def compose(folder):
    pages = []
    for i, (frame, text) in enumerate(SHOTS, 1):
        shot = Image.open(folder / f"{frame}.png").convert("RGB")
        page = Image.new("RGB", SIZE, (24, 24, 28))
        scene = shot.crop(SCENE)
        page.paste(scene.resize((scene.width * 2, scene.height * 2), Image.LANCZOS), (10, 240))
        page.paste(shot.crop(INSPECTOR).resize((600, 530), Image.LANCZOS), (670, 140))
        ImageDraw.Draw(page).text((120, 14), f"{i}/{len(SHOTS)} {text}", font=font(34), fill=(255, 190, 90))
        pages.append(page)
    return pages


if __name__ == "__main__":
    run(capture, compose, "G.O.M.I 技を1コマずつ送る", sys.argv[1:])
