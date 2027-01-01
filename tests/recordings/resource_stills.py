"""録画用: Resource(HP と持ち物)を初期値に戻した時・再現テストを巻き戻した時の値を拡大して見せる(recording.json の走りが使う)。

起動するたびに build/Debug/GomiEditor.exe を隠した窓(GOMI_HIDDEN=1)で見本の Pickup シーンに対して動かして撮る。
数字は全部エディタの Resource パネルが出したもの。resources.json には保存しない。

  python tests/recordings/resource_stills.py                窓で見せる(録画用)
  python tests/recordings/resource_stills.py --check <dir>  窓を出さず、見せる絵を <dir> に PNG で書く
"""
import os
import subprocess
import sys

from PIL import Image, ImageDraw

from editor_stills import EDITOR, ROOT, SCENE, SIZE, font, run

PANEL = (1228, 84, 1600, 284)   # Resource パネル
STATUS = (0, 879, 200, 899)     # 下の帯の左(再生中か・フレーム番号)
MESSAGE = (1240, 879, 1600, 899)  # 下の帯の右(最後の警告・お知らせ)
COMMANDS = [(10, "window.resources"), (20, "resource.set=PlayerStatus.hp 9"), (40, "replay.run=pickup"), (60, "resource.reload"),
            (80, "replay.run=pickup"), (290, "replay.seek=60"), (320, "play.pause"), (460, "play.toggle")]
SHOTS = [
    (15, "再生する前: 初期値は hp 3・key 1"),
    (30, "止めたまま hp を 9 に変えた"),
    (50, "そのまま再現テストを押した: 始まらず hp 9 のまま(右下に警告)"),
    (70, "初期値を読み直した: hp が 3 に戻る"),
    (280, "最後まで流した: トゲで hp 2、拾って gem 3"),
    (310, "60フレーム目へ巻き戻した: hp 3・gem 1 に戻る"),
    (450, "もう一度最後まで流した: また hp 2・gem 3"),
    (480, "停止した: 初期値の hp 3・key 1 に戻る"),
]


def capture(folder):
    args = [str(EDITOR), "--project", str(ROOT / "samples/Demo"), "--world", "Pickup", "--frames", str(SHOTS[-1][0] + 5)]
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
        page.paste(shot.crop(SCENE).resize((520, 386), Image.LANCZOS), (10, 140))
        page.paste(shot.crop(PANEL).resize((730, 392), Image.LANCZOS), (540, 140))
        page.paste(shot.crop(STATUS).resize((540, 54), Image.LANCZOS), (10, 640))
        page.paste(shot.crop(MESSAGE).resize((720, 40), Image.LANCZOS), (555, 650))
        draw = ImageDraw.Draw(page)
        draw.text((120, 14), f"{i}/{len(SHOTS)} {text}", font=font(34), fill=(255, 190, 90))
        draw.text((540, 90), "エディタの Resource パネル", font=font(26), fill=(200, 200, 200))
        draw.text((10, 590), "エディタの下の帯(左: フレーム番号、右: 最後に出た警告。次が出るまで残る)", font=font(26), fill=(200, 200, 200))
        pages.append(page)
    return pages


if __name__ == "__main__":
    run(capture, compose, "G.O.M.I Resource を戻す", sys.argv[1:])
