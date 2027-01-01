"""録画用: 見本のボス戦(samples/Demo の Boss シーン)の技を、1フレームも抜かずに1枚ずつ見せる(recording.json の走りが使う)。

起動するたびに build/Debug/GomiEngine.exe を隠した窓(GOMI_HIDDEN=1)で動かして撮る。数字と区間の名前は全部ゲームの画面に出ている物。
attack・dodge・parry は1フレーム1.05秒ずつ、chain は技のつなぎと左向きの攻撃、walk は技の間に歩くキーを押し続けた時を、場面ごとに2.5秒ずつ。

  python tests/recordings/boss_stills.py attack                窓で見せる(録画用)
  python tests/recordings/boss_stills.py attack --check <dir>  窓を出さず、見せる絵を <dir> に PNG で書く
"""
import json
import os
import subprocess
import sys

from PIL import Image, ImageDraw

import editor_stills
from editor_stills import ROOT, SIZE, font, run

CROP = (110, 20, 790, 570)
START = 60  # 技のキーを押す表示(この表示で1フレーム目になる)
WALK = ["--key", "10-48:D"]  # 攻撃が届く所まで歩く
NAMES = {"attack": ("攻撃", "J"), "dodge": ("回避", "K"), "parry": ("受け流し", "L")}
EARLY = 14  # 攻撃の cancel より前に、もう一度 J を押すフレーム


def single(name):
    clip = json.loads((ROOT / f"samples/Demo/assets/motions/{name}.json").read_text(encoding="utf-8"))
    label, key = NAMES[name]
    keys = [*(WALK if name == "attack" else []), "--key", f"{START}:{key}"]
    if name == "attack":
        keys += ["--key", f"{START + EARLY}:J"]
    shots = [(START - 5, f"{label}({key})を出す前")]
    for f in range(1, clip["frames"] + 1):
        note = f"{label} {f}フレーム目"
        if name == "attack" and f == EARLY + 1:
            note += "(Jをもう一度押した。早すぎるので出ない)"
        shots.append((START + f - 1, note))
    shots.append((START + clip["frames"] + 2, f"{label}が終わった後"))
    return keys, shots


def chain():
    # 攻撃の20フレーム目に J を押し直す → その攻撃の20フレーム目に K → 回避でボスを抜け、左を向いて攻撃
    again, dodge, through = START + 20, START + 40, START + 60
    left = through + 40
    keys = [*WALK, "--key", f"{START}:J", "--key", f"{again}:J", "--key", f"{dodge}:K", "--key", f"{through}:K",
            "--key", f"{left}-{left + 11}:A", "--key", f"{left + 20}:J"]
    return keys, [
        (again - 1, "攻撃の20フレーム目(cancel の区間に入った)"),
        (again, "次のフレームで J: 攻撃が1フレーム目から出直す"),
        (again + 7, "2回目の攻撃が当たり、HP がもう1減った"),
        (dodge, "2回目の攻撃の cancel で K: 回避に替わる"),
        (through + 30, "回避を2回続けて、ボスの右へ抜けた"),
        (left + 27, "左を向いて攻撃: 箱が左に出て HP が1減った"),
    ]


def walk():
    # 攻撃と受け流しの2フレーム目から、歩くキーを技が終わった後まで押し続ける。その後ボスまで歩き、重なる回避の色を見せる
    parry, dodge = START + 90, START + 180
    keys = ["--key", f"{START}:J", "--key", f"{START + 1}-{START + 45}:A",
            "--key", f"{parry}:L", "--key", f"{parry + 1}-{parry + 80}:D", "--key", f"{dodge}:K"]
    return keys, [
        (START, "攻撃の1フレーム目。次から A を押し続ける"),
        (START + 29, "攻撃の30フレーム目。A を押したままでも動かない"),
        (START + 44, "攻撃が終わった後。同じ A で左へ歩き出した"),
        (parry, "受け流しの1フレーム目。次から D を押し続ける"),
        (parry + 23, "受け流しの24フレーム目。D を押したままでも動かない"),
        (parry + 38, "受け流しが終わった後。同じ D で右へ歩き出した"),
        (dodge + 13, "回避の14フレーム目。ボスと重なっても青緑に見える"),
    ]


def left_edge(shot):
    """自機の左端の x(自機の頭の高さの行で、壁の色でない最初の点)"""
    wall = shot.getpixel((2, 410))
    return next(x for x in range(shot.width) if shot.getpixel((x, 410)) != wall)


def main(name, rest):
    scenes = {"chain": chain, "walk": walk}
    keys, shots = scenes[name]() if name in scenes else single(name)
    if name not in scenes:
        editor_stills.HOLD = 1.05

    def capture(folder):
        args = [str(ROOT / "build/Debug/GomiEngine.exe"), "--project", str(ROOT / "samples/Demo"), "--world", "Boss",
                "--fixed-dt", "60", "--no-wait", *keys, "--frames", str(shots[-1][0] + 5)]
        for frame, _ in shots:
            args += ["--screenshot", f"{frame}:{folder / f'{frame}.png'}"]
        subprocess.run(args, env={**os.environ, "GOMI_HIDDEN": "1"}, creationflags=subprocess.CREATE_NO_WINDOW,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25, check=True)

    def compose(folder):
        pages, base = [], 0
        for i, (frame, text) in enumerate(shots, 1):
            shot = Image.open(folder / f"{frame}.png").convert("RGB")
            if name == "walk" and i <= 6:  # 技を出した時の左端に線を引き、今の左端の数字と並べる
                edge = left_edge(shot)
                if i in (1, 4):
                    base = edge
                draw = ImageDraw.Draw(shot)
                draw.line((base, 330, base, 520), fill=(255, 255, 0), width=1)
                draw.text((base + 6, 330), f"線: 技を出した時の左端 {base}", font=font(16), fill=(255, 255, 0))
                draw.text((base + 6, 355), f"今の左端: {edge}", font=font(20), fill=(255, 255, 255))
            shot = shot.crop(CROP)
            shot = shot.resize((SIZE[1] * shot.width // shot.height - 90, SIZE[1] - 76), Image.LANCZOS)
            page = Image.new("RGB", SIZE, (24, 24, 28))
            page.paste(shot, ((SIZE[0] - shot.width) // 2, 76))
            ImageDraw.Draw(page).text((120, 14), f"{i}/{len(shots)} {text}", font=font(34), fill=(255, 190, 90))
            pages.append(page)
        return pages

    run(capture, compose, "G.O.M.I 見本のボス戦", rest)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2:])
