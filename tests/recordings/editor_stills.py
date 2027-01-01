"""録画用: エディタの「Δt 1/60 固定」の再生と1コマ送りを、文字が読める大きさで見せる(recording.json の走りが使う)。

起動するたびに、build/Debug/GomiEditor.exe を隠した窓(GOMI_HIDDEN=1)で --command の手順どおりに動かして画面を撮り、
上の帯・シーンの画面・下の帯を切り出して拡大し、1枚 HOLD 秒ずつ順に見せて閉じる。画面の数字は全部エディタが出したもの。

  python tests/recordings/editor_stills.py                窓で見せる(録画用)
  python tests/recordings/editor_stills.py --check <dir>  窓を出さず、見せる絵を <dir> に PNG で書く
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
EDITOR = ROOT / "build/Debug/GomiEditor.exe"
HOLD = 2.5
FIRST_HOLD = 5  # 録り始めるまでの間に最初の1枚が終わらないように長く出す
LAST_HOLD = 4.5  # 走りの seconds を閉じる前で切る(閉じた後ろのデスクトップを録らない)ための余り
SIZE = (1280, 800)
# エディタの窓(1600x900)の中の場所
TOOLBAR = (0, 30, 360, 56)
SCENE = (382, 84, 1118, 631)
STATUS = (0, 879, 180, 899)

# エディタに送る操作(表示の番号, コマンド)。再生の開始は「Δt 1/60 固定」オンのまま
COMMANDS = [(30, "play.toggle"), (160, "play.toggle"), (180, "play.fixedStep"), (190, "play.toggle"),
            (290, "play.pause"), (320, "play.step"), (340, "play.step"), (360, "play.pause"), (430, "play.toggle")]
# 撮る表示の番号と、その時点の説明
SHOTS = [
    (25, "固定オン", "再生する前"),
    (90, "固定オン", "再生を押して\n60回表示した後"),
    (130, "固定オン", "さらに\n40回表示した後"),
    (170, "固定オン", "停止を押した後\n(元の位置に戻る)"),
    (300, "固定オフ", "再生してから\n一時停止を押した後"),
    (318, "固定オフ", "一時停止のまま\n18回表示した後\n(進まない)"),
    (330, "固定オフ", "1コマ送りを\n1回押した後"),
    (350, "固定オフ", "1コマ送りを\nもう1回押した後"),
    (420, "固定オフ", "再開した後"),
    (440, "固定オフ", "停止を押した後\n(元の位置に戻る)"),
]


def font(size):
    return ImageFont.truetype("C:/Windows/Fonts/meiryo.ttc", size)


def capture(folder):
    args = [str(EDITOR), "--project", str(ROOT / "samples/Demo"), "--world", "Field", "--frames", str(SHOTS[-1][0] + 5)]
    for frame, command in COMMANDS:
        args += ["--command", f"{frame}:{command}"]
    for frame, _, _ in SHOTS:
        args += ["--screenshot", f"{frame}:{folder / f'{frame}.png'}"]
    subprocess.run(args, env={**os.environ, "GOMI_HIDDEN": "1"}, creationflags=subprocess.CREATE_NO_WINDOW,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25, check=True)


def compose(folder):
    pages = []
    for i, (frame, mode, text) in enumerate(SHOTS, 1):
        shot = Image.open(folder / f"{frame}.png").convert("RGB")

        def part(box, scale):
            piece = shot.crop(box)
            return piece.resize((piece.width * scale, piece.height * scale), Image.LANCZOS)

        page = Image.new("RGB", SIZE, (24, 24, 28))
        page.paste(part(TOOLBAR, 3), (0, 50))
        page.paste(shot.crop(SCENE), (0, 140))
        page.paste(part(STATUS, 5), (0, 695))
        draw = ImageDraw.Draw(page)
        draw.text((120, 6), f"エディタの画面の拡大(上の帯・シーン・下の帯) {i}/{len(SHOTS)}", font=font(26), fill=(200, 200, 200))
        draw.text((770, 180), f"Δt 1/60 {mode}", font=font(44), fill=(255, 190, 90))
        draw.multiline_text((770, 270), text, font=font(44), fill=(255, 255, 255), spacing=14)
        pages.append(page)
    return pages


def show(pages, title):
    import tkinter
    from PIL import ImageTk
    root = tkinter.Tk()
    root.title(title)
    root.resizable(False, False)
    images = [ImageTk.PhotoImage(p) for p in pages]
    label = tkinter.Label(root, image=images[0], borderwidth=0)
    label.pack()

    def turn(i):
        if i == len(images):
            root.destroy()
            return
        label.configure(image=images[i])
        root.after(int((FIRST_HOLD if i == 0 else LAST_HOLD if i == len(images) - 1 else HOLD) * 1000), turn, i + 1)

    turn(0)
    root.mainloop()


def run(capture, compose, title, argv):
    """撮って並べ、窓で順に見せる(--check <dir> なら PNG で書くだけ)。他の録画用の手順からも使う"""
    with tempfile.TemporaryDirectory() as tmp:
        capture(Path(tmp))
        pages = compose(Path(tmp))
    if len(argv) == 2 and argv[0] == "--check":
        out = Path(argv[1])
        out.mkdir(parents=True, exist_ok=True)
        for i, page in enumerate(pages, 1):
            page.save(out / f"{i:02}.png")
    else:
        show(pages, title)


if __name__ == "__main__":
    run(capture, compose, "G.O.M.I エディタの画面の拡大", sys.argv[1:])
