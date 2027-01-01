"""録画用: エディタで止めている間に技の JSON を直すと、次の再生から効くことを見せる(recording.json の走りが使う)。

起動するたびに MotionTrial のコピーを verify/motion-edit-copy に作り(元の JSON は変えない)、build/Debug/GomiEditor.exe を
隠した窓(GOMI_HIDDEN=1)で動かす。再生 → 停止 → slash.json の当たりを 8〜11 から 10〜11 に書き換え → もう一度再生、の画面を撮る。

  python tests/recordings/motion_edit_stills.py                窓で見せる(録画用)
  python tests/recordings/motion_edit_stills.py --check <dir>  窓を出さず、見せる絵を <dir> に PNG で書く
"""
import os
import shutil
import subprocess
import sys
import time

from PIL import Image, ImageDraw

from editor_stills import EDITOR, ROOT, SIZE, font, run
from motion_stills import CLOSE, INSPECTOR, SCENE

COPY = ROOT / "verify/motion-edit-copy"
CLIP = COPY / "assets/motions/slash.json"
OLD, NEW = '"from": 8,', '"from": 10,'
LOG = (272, 658, 912, 758)  # 下の「ログ」
EDIT_AFTER = 140  # この番号の画面が撮れたら書き換える(停止は 120)。次の再生 300 までにエディタが 30 フレームごとの見回りで気づく
COMMANDS = [(30, "play.toggle"), (56, "play.pause"), (80, "play.step"), (120, "play.toggle"),
            (300, "play.toggle"), (326, "play.pause"), (350, "play.step"), (370, "play.step"), (390, "play.step")]
SHOTS = [
    (70, "直す前の再生: 7フレーム目。まだ当たらない"),
    (100, "直す前の再生: 8フレーム目で当たる(的が白い)"),
    (EDIT_AFTER, "再生を止めた(JSON はまだ直していない)"),
    (290, "止めたまま JSON を直した: 当たりは 10 から"),
    (360, "直した後の再生: 8フレーム目。当たらない"),
    (380, "直した後の再生: 9フレーム目。当たらない"),
    (400, "直した後の再生: 10フレーム目で当たる(的が白い)"),
]
hit_lines = {}  # 撮った時に JSON に書いてあった当たりの行


def hit_line():
    return next(line.strip() for line in CLIP.read_text(encoding="utf-8").splitlines() if '"hit"' in line)


def capture(folder):
    if COPY.exists():
        shutil.rmtree(COPY)
    for name in ("assets", "game", "build/bin"):
        shutil.copytree(ROOT / "samples/MotionTrial" / name, COPY / name)
    shutil.copy(ROOT / "samples/MotionTrial/project.json", COPY)
    args = [str(EDITOR), "--project", str(COPY), "--world", "Motion", "--select", "0", *CLOSE,
            "--click", "18:427,646", "--key", "50-54:J", "--key", "320-324:J", "--frames", str(SHOTS[-1][0] + 5)]
    for frame, command in COMMANDS:
        args += ["--command", f"{frame}:{command}"]
    for frame, _ in SHOTS:
        args += ["--screenshot", f"{frame}:{folder / f'{frame}.png'}"]
    before = hit_line()
    editor = subprocess.Popen(args, env={**os.environ, "GOMI_HIDDEN": "1"}, creationflags=subprocess.CREATE_NO_WINDOW,
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        limit = time.monotonic() + 20
        while not (folder / f"{EDIT_AFTER}.png").exists():
            if editor.poll() is not None or time.monotonic() > limit:
                raise RuntimeError("停止した後の画面が撮れない")
            time.sleep(0.01)
        text = CLIP.read_text(encoding="utf-8")
        if text.count(OLD) != 1:
            raise RuntimeError(f"slash.json に {OLD} が1つだけ無い")
        new = CLIP.with_suffix(".new")
        new.write_text(text.replace(OLD, NEW), encoding="utf-8")
        os.replace(new, CLIP)  # 書きかけをエディタに読ませない
        if editor.wait(timeout=20) != 0:
            raise RuntimeError("エディタが失敗した")
    finally:
        if editor.poll() is None:
            editor.kill()
    for frame, _ in SHOTS:
        hit_lines[frame] = before if frame <= EDIT_AFTER else hit_line()


def compose(folder):
    pages = []
    for i, (frame, text) in enumerate(SHOTS, 1):
        shot = Image.open(folder / f"{frame}.png").convert("RGB")
        page = Image.new("RGB", SIZE, (24, 24, 28))
        scene = shot.crop(SCENE)
        page.paste(scene.resize((scene.width * 2, scene.height * 2), Image.LANCZOS), (10, 90))
        page.paste(shot.crop(INSPECTOR).resize((600, 530), Image.LANCZOS), (670, 90))
        page.paste(shot.crop(LOG).resize((1280, 200), Image.LANCZOS), (0, 630))
        draw = ImageDraw.Draw(page)
        draw.text((120, 14), f"{i}/{len(SHOTS)} {text}", font=font(34), fill=(255, 190, 90))
        draw.text((20, 400), "slash.json の当たりの行(今のファイル)", font=font(24), fill=(200, 200, 200))
        start = hit_lines[frame].split('"box"')[0].rstrip(" ,")
        draw.text((20, 440), start, font=font(30), fill=(120, 230, 140) if frame > EDIT_AFTER else (255, 255, 255))
        draw.text((20, 590), "エディタの「ログ」", font=font(24), fill=(200, 200, 200))
        pages.append(page)
    return pages


if __name__ == "__main__":
    run(capture, compose, "G.O.M.I 止めて技の JSON を直す", sys.argv[1:])
