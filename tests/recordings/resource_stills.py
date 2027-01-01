"""録画用: Resource(HP と持ち物)を初期値に戻した時・再現テストを巻き戻した時の値を拡大して見せる(recording.json の走りが使う)。

起動するたびに build/Debug/GomiEditor.exe を隠した窓(GOMI_HIDDEN=1)で見本の Pickup シーンに対して動かして撮る。
数字は全部エディタの Resource パネルが出したもの。resources.json には保存しない。

boss を付けると、Boss シーンで再現テスト boss の場面を行き来して、ボス戦の Resource(BossRun・BossLoop)の値を見せる。

  python tests/recordings/resource_stills.py [boss]                窓で見せる(録画用)
  python tests/recordings/resource_stills.py [boss] --check <dir>  窓を出さず、見せる絵を <dir> に PNG で書く
"""
import os
import subprocess
import sys

from PIL import Image, ImageDraw

from editor_stills import EDITOR, ROOT, SCENE, SIZE, font, run

PANEL = (1228, 84, 1600, 404)   # Resource パネル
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

# replay.seek は、その場面まで流すか巻き戻すかして一時停止する。場面は samples/Demo/tests/replays/boss.json のフレーム番号
BOSS_COMMANDS = [(10, "window.resources"), (40, "replay.run=boss"), (60, "replay.seek=63"), (100, "replay.seek=282"), (140, "replay.seek=290"),
                 (180, "replay.seek=346"), (220, "replay.seek=783"), (300, "replay.seek=100"), (340, "play.toggle")]
BOSS_SHOTS = [
    (30, "再生する前: hp 3・parries 0・loop 1"),
    (90, "63フレーム目で一時停止: 1回当たって hp 2"),
    (130, "282フレーム目: もう1回当たって hp 1"),
    (170, "290フレーム目: 倒れて loop 2。hp は 3 に戻る"),
    (210, "346フレーム目: 受け流して parries 1。hp 3 のまま"),
    (290, "最後(783): 3回受け流して倒した。parries 3・loop 2"),
    (330, "100フレーム目へ巻き戻した: hp 2・parries 0・loop 1"),
    (370, "停止した: 初期値の hp 3・parries 0・loop 1 に戻る"),
]
BOSS_NOTE = "止めている間・一時停止の間はゲームが進まないので、\nゲームが毎フレーム描く字と当たりの箱は出ない(四角だけ)"


def capture(folder, world="Pickup", commands=COMMANDS, shots=SHOTS):
    args = [str(EDITOR), "--project", str(ROOT / "samples/Demo"), "--save-dir", str(folder / "saves"), "--world", world,
            "--frames", str(shots[-1][0] + 5)]
    for frame, command in commands:
        args += ["--command", f"{frame}:{command}"]
    for frame, _ in shots:
        args += ["--screenshot", f"{frame}:{folder / f'{frame}.png'}"]
    subprocess.run(args, env={**os.environ, "GOMI_HIDDEN": "1"}, creationflags=subprocess.CREATE_NO_WINDOW,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25, check=True)


def compose(folder, shots=SHOTS, note=None):
    """note があれば、下の帯の右(最後の警告)の代わりにその字を出す"""
    pages = []
    for i, (frame, text) in enumerate(shots, 1):
        shot = Image.open(folder / f"{frame}.png").convert("RGB")
        page = Image.new("RGB", SIZE, (24, 24, 28))
        page.paste(shot.crop(SCENE).resize((520, 386), Image.LANCZOS), (10, 140))
        page.paste(shot.crop(PANEL).resize((558, 480), Image.LANCZOS), (540, 130))
        page.paste(shot.crop(STATUS).resize((540, 54), Image.LANCZOS), (10, 690))
        draw = ImageDraw.Draw(page)
        if note:
            draw.multiline_text((575, 680), note, font=font(24), fill=(200, 200, 200), spacing=8)
        else:
            page.paste(shot.crop(MESSAGE).resize((720, 40), Image.LANCZOS), (555, 700))
        draw.text((120, 14), f"{i}/{len(shots)} {text}", font=font(34), fill=(255, 190, 90))
        draw.text((540, 90), "エディタの Resource パネル", font=font(26), fill=(200, 200, 200))
        draw.text((10, 640), "エディタの下の帯(フレーム番号)" if note else "エディタの下の帯(左: フレーム番号、右: 最後に出た警告。次が出るまで残る)", font=font(26), fill=(200, 200, 200))
        pages.append(page)
    return pages


if __name__ == "__main__":
    if sys.argv[1:2] == ["boss"]:
        run(lambda folder: capture(folder, "Boss", BOSS_COMMANDS, BOSS_SHOTS), lambda folder: compose(folder, BOSS_SHOTS, BOSS_NOTE),
            "G.O.M.I ボス戦の Resource", sys.argv[2:])
    else:
        run(capture, compose, "G.O.M.I Resource を戻す", sys.argv[1:])
