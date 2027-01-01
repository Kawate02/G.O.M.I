"""録画用: セーブして閉じ、起動し直すと続きから始まる・壊れたセーブと再現テストの時にどうなるかを見せる(recording.json の走りが使う)。

起動するたびに build/Debug/GomiEngine.exe を隠した窓(GOMI_HIDDEN=1)で、花を植えてセーブするだけのゲーム tests/save_sample に対して
動かして撮る。セーブは一時フォルダ(--save-dir)に書く。右の字は、撮った時にそのフォルダにあったファイルをそのまま読んだもの。

  python tests/recordings/save_stills.py                窓で見せる(録画用)
  python tests/recordings/save_stills.py --check <dir>  窓を出さず、見せる絵を <dir> に PNG で書く
"""
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

from PIL import Image, ImageDraw

from editor_stills import ROOT, SIZE, font, run

ENGINE = ROOT / "build/Debug/GomiEngine.exe"
PAGES = [
    ("first10", "1回目の起動: セーブが無いので、花の無い庭から"),
    ("first60", "花が2つ植わり、ゲームがセーブした"),
    ("again", "閉じて起動し直した: すぐに同じ場所に花が2つ"),
    ("broken", "セーブを途中で切って起動: 落ちずに花の無い庭から"),
    ("real", "別のセーブ(花1つ)を置いて普通に起動: 花が1つ"),
    ("replay10", "同じ置き場で再現テスト: 花1つのセーブは見ない"),
    ("replay60", "再現テストの中でセーブした後も、置き場は花1つのまま"),
]


def listing(saves):
    """置き場の中のファイルの名前と中身の要約"""
    lines = []
    for path in sorted(saves.glob("*")):
        lines.append(path.name)
        try:
            garden = json.loads(path.read_text("utf-8"))["resources"]["Garden"]
            lines.append(f"   day {garden['day']}")
            lines += [f"   花 {x:g}, {y:g}" for x, y in garden["flowers"]]
        except ValueError:
            lines.append("   (途中で切れている)")
    return lines or ["(空)"]


def play(folder, saves, shots, *args):
    """shots は { 歩の番号: 絵の名前 }。最後の歩で閉じ、その時の置き場の中身を最後の絵の名前で残す"""
    command = [str(ENGINE), "--project", str(ROOT / "tests/save_sample"), "--save-dir", str(saves), "--no-wait", *args]
    for frame, name in shots.items():
        command += ["--screenshot", f"{frame}:{folder / name}.png"]
    subprocess.run(command, env={**os.environ, "GOMI_HIDDEN": "1"}, creationflags=subprocess.CREATE_NO_WINDOW,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25)
    name = list(shots.values())[-1]
    (folder / f"{name}.txt").write_text("\n".join(listing(saves)), "utf-8")


def capture(folder):
    def saving():
        saves = folder / "a"
        play(folder, saves, {10: "first10"}, "--frames", "10")
        play(folder, saves, {60: "first60"}, "--frames", "60")
        play(folder, saves, {5: "again"}, "--frames", "5")
        file = saves / "save.json"
        file.write_bytes(file.read_bytes()[:80])
        play(folder, saves, {5: "broken"}, "--frames", "5")

    def replaying():
        saves, record = folder / "b", folder / "garden.json"
        saves.mkdir()
        garden = {"day": 5, "age": 100, "flowers": [[375, 150]]}
        (saves / "save.json").write_text(json.dumps({"format": 1, "engine": "0.2.2", "resources": {"Garden": garden}}), "utf-8")
        play(folder, saves, {5: "real"}, "--frames", "5")
        play(folder, saves, {60: "record"}, "--frames", "60", "--record", str(record))
        play(folder, saves, {10: "replay10", 60: "replay60"}, "--replay", str(record), "--replay-out", str(folder / "out"))
        (folder / "replay10.txt").write_text((folder / "real.txt").read_text("utf-8"), "utf-8")

    with ThreadPoolExecutor(2) as pool:
        for task in [pool.submit(saving), pool.submit(replaying)]:
            task.result()


def compose(folder):
    pages = []
    for i, (name, text) in enumerate(PAGES, 1):
        shot = Image.open(folder / f"{name}.png").convert("RGB")
        page = Image.new("RGB", SIZE, (24, 24, 28))
        page.paste(shot.resize((800, 800 * shot.height // shot.width), Image.LANCZOS), (10, 130))
        draw = ImageDraw.Draw(page)
        draw.text((120, 14), f"{i}/{len(PAGES)} {text}", font=font(34), fill=(255, 190, 90))
        draw.text((10, 90), "ゲームの画面(白=花 右上の黄色=セーブあり)", font=font(26), fill=(200, 200, 200))
        draw.text((830, 90), "セーブの置き場の中", font=font(26), fill=(200, 200, 200))
        draw.multiline_text((830, 140), (folder / f"{name}.txt").read_text("utf-8"), font=font(28), fill=(255, 255, 255), spacing=12)
        pages.append(page)
    return pages


if __name__ == "__main__":
    run(capture, compose, "G.O.M.I セーブ", sys.argv[1:])
