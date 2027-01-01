"""録画用: 触れたら消える物(見本の Pickup シーン)の、触れる直前と直後の画面を1枚ずつ見せる(recording.json の走りが使う)。

自機は速いので、そのまま録ると1秒に1枚の静止画では触れた所が見えない。起動するたびに build/Debug/GomiEngine.exe を
隠した窓(GOMI_HIDDEN=1)で動かして撮る。

  python tests/recordings/pickup_stills.py                窓で見せる(録画用)
  python tests/recordings/pickup_stills.py --check <dir>  窓を出さず、見せる絵を <dir> に PNG で書く
"""
import os
import subprocess
import sys

from PIL import Image, ImageDraw

from editor_stills import ROOT, SIZE, font, run

# 撮る表示の番号と説明。2つ目の四角に触れる所は手前の黒い建物の陰になるので、陰に入る前と出た後を撮る
SHOTS = [
    (28, "1つ目の四角に触れる直前(自機のすぐ右に四角)"),
    (31, "3回表示した後: 触れた四角が消えた"),
    (61, "トゲに触れる直前(自機の右の白い点2つ)"),
    (67, "6回表示した後: 触れたトゲが消えた"),
    (90, "2つ目の四角に近づく(右に四角)"),
    (130, "40回表示した後: 触れた四角が消えた"),
]
CROP = (0, 190, 500, 470)  # 800x600 の画面のうち、自機と触れる物が映る所


def capture(folder):
    args = [str(ROOT / "build/Debug/GomiEngine.exe"), "--project", str(ROOT / "samples/Demo"), "--world", "Pickup",
            "--fixed-dt", "60", "--frames", str(SHOTS[-1][0] + 5)]
    for frame, _ in SHOTS:
        args += ["--screenshot", f"{frame}:{folder / f'{frame}.png'}"]
    subprocess.run(args, env={**os.environ, "GOMI_HIDDEN": "1"}, creationflags=subprocess.CREATE_NO_WINDOW,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25, check=True)


def compose(folder):
    pages = []
    for i, (frame, text) in enumerate(SHOTS, 1):
        shot = Image.open(folder / f"{frame}.png").convert("RGB").crop(CROP)
        shot = shot.resize((SIZE[0], SIZE[0] * shot.height // shot.width), Image.LANCZOS)
        page = Image.new("RGB", SIZE, (24, 24, 28))
        page.paste(shot, (0, 76))
        ImageDraw.Draw(page).text((120, 14), f"{i}/{len(SHOTS)} {text}", font=font(34), fill=(255, 190, 90))
        pages.append(page)
    return pages


if __name__ == "__main__":
    run(capture, compose, "G.O.M.I 触れたら消える物", sys.argv[1:])
