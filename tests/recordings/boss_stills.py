"""録画用: 見本のボス戦(samples/Demo の Boss シーン)の技を、1フレームも抜かずに1枚ずつ見せる(recording.json の走りが使う)。

起動するたびに build/Debug/GomiEngine.exe を隠した窓(GOMI_HIDDEN=1)で動かして撮る。数字と区間の名前は全部ゲームの画面に出ている物。
attack・dodge・parry は1フレーム1.05秒ずつ、chain は技のつなぎと左向きの攻撃、walk は技の間に歩くキーを押し続けた時を、場面ごとに2.5秒ずつ。
この5つは自機だけを見せるので、ボスが技を出さないようにした写しで撮る。
evade(ボスの stab を回避)・guard(ボスの swing を受け流す)は1フレーム1.05秒ずつ、boss はボスの技2つ、loop は倒れて次の周へ行き、
起動し直しても続く所を、場面ごとに2.5秒ずつ。miss は回避・受け流しの区間の1フレーム外で stab が当たる所を、当たる前と当たった歩の2枚ずつ。
セーブは一時フォルダに書く(本物のセーブには触らない)。

  python tests/recordings/boss_stills.py attack                窓で見せる(録画用)
  python tests/recordings/boss_stills.py attack --check <dir>  窓を出さず、見せる絵を <dir> に PNG で書く
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw

import editor_stills
from editor_stills import ROOT, SIZE, font, run

CROP = (20, 20, 790, 570)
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


def evade():
    # stab が当たり始めるのは166歩目。当たらない所で swing をやり過ごしてから近づき、158歩目に K(当たる歩に回避の9フレーム目)
    return ["--key", "75-94:D", "--key", "158:K"], [
        (156, "ボスの stab が来る前。HP 3"),
        *((157 + f, f"回避 {f}フレーム目" + ("(stab が当たる所。HP は減らない)" if f == 9 else "")) for f in range(1, 25)),
        (183, "回避が終わった後。HP 3 のまま"),
    ]


def guard():
    # 先に左へ下がって stab をやり過ごす。2回目の swing が当たり始めるのは283歩目。278歩目に L(当たる歩に受け流しの6フレーム目)
    return ["--key", "10-29:A", "--key", "175-239:D", "--key", "278:L"], [
        (276, "ボスの swing が来る前。HP 3・PARRY 0"),
        *((277 + f, f"受け流し {f}フレーム目" + ("(swing が当たる所。PARRY が 1 に)" if f == 6 else "")) for f in range(1, 25)),
        (304, "受け流しが終わった後。HP 3 のまま"),
    ]


def boss():
    return ["--key", "175-284:D"], [
        (20, "swing の出だし: まだ何も無い"),
        (45, "swing の warn: オレンジは「この後に当たる」の合図"),
        (63, "swing の hit: 近くだけに届く。離れた自機には当たらない"),
        (151, "次の技 stab の warn"),
        (168, "stab の hit: 低く遠くまで届く。当たって白く光り HP 2"),
        (300, "自機がボスの右へ歩いて抜けた"),
        (390, "次の stab は右を向いて出す。また当たり HP 1"),
    ]


# 歩かずにいると stab が当たり始めるのは166歩目。その歩が区間の1フレーム外になるように押す(キー, 当たる歩のフレーム, 説明)
MISS_HIT = 166
MISS = [
    ("K", 3, "回避 3フレーム目(evade は4から)"),
    ("K", 16, "回避 16フレーム目(evade は15まで)"),
    ("L", 2, "受け流し 2フレーム目(parry は3から)"),
    ("L", 11, "受け流し 11フレーム目(parry は10まで)"),
]


def miss_shots():
    return [(f"{i}-{frame}", text) for i, (_, f, label) in enumerate(MISS)
            for frame, text in ((MISS_HIT - 1, f"次が{label}。まだ HP 3"), (MISS_HIT, f"{label}に当たる: HP 2"))]


def capture_miss(folder):
    for i, (key, f, _) in enumerate(MISS):
        play(ROOT / "samples/Demo", folder / "saves", ["--key", f"{MISS_HIT - f + 1}:{key}"],
             {frame: f"{i}-{frame}" for frame in (MISS_HIT - 1, MISS_HIT)}, folder)


def quiet(work):
    """ボスが技を出さない見本の写し(自機の技だけを見せる走り用)。写す先は build/ の下(%TEMP% に置いた見本は開かない決まり)"""
    project = Path(work) / "project"
    for name in ("assets", "build/bin"):
        shutil.copytree(ROOT / "samples/Demo" / name, project / name)
    shutil.copy(ROOT / "samples/Demo/project.json", project)
    path = project / "assets/scenes/Boss.json"
    scene = json.loads(path.read_text("utf-8"))
    for entity in scene["entities"]:
        if "Boss" in entity["components"]:
            entity["components"]["Boss"]["attacks"] = []
    path.write_text(json.dumps(scene), "utf-8")
    return project


def play(project, saves, keys, shots, folder):
    """shots は { 歩の番号: 絵の名前 }。最後の歩の5歩後に閉じる"""
    args = [str(ROOT / "build/Debug/GomiEngine.exe"), "--project", str(project), "--save-dir", str(saves), "--world", "Boss",
            "--fixed-dt", "60", "--no-wait", *keys, "--frames", str(max(shots) + 5)]
    for frame, name in shots.items():
        args += ["--screenshot", f"{frame}:{folder / name}.png"]
    subprocess.run(args, env={**os.environ, "GOMI_HIDDEN": "1"}, creationflags=subprocess.CREATE_NO_WINDOW,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25, check=True)


def listing(saves):
    """置き場の中のファイルの名前と、ボス戦の Resource の中身"""
    lines = []
    for path in sorted(saves.glob("*")):
        lines.append(path.name)
        try:
            resources = json.loads(path.read_text("utf-8"))["resources"]
            for name in ("BossLoop", "BossRun"):
                lines += [f"  {name}", *(f"    {k}: {v}" for k, v in resources[name].items())]
        except ValueError:
            lines.append("  (途中で切れている)")
    return "\n".join(lines or ["(空)"])


LOOP = [
    ("hit", "1周目: 攻撃が3回当たり、BOSS HP 10 → 7"),
    ("before", "倒れる前: HP 1・PARRY 1・BOSS HP 7"),
    ("next", "倒れた直後: LOOP 2。HP 3・PARRY 0・BOSS HP 10 に戻った"),
    ("again", "閉じて起動し直した: LOOP 2 から続く"),
    ("third", "そこでまた倒れた: LOOP 3。セーブも 3 に"),
    ("broken", "セーブを途中で切って起動: 落ちずに LOOP 1 から"),
]


def capture_loop(folder):
    saves, demo = folder / "saves", ROOT / "samples/Demo"
    walk_in, parry = ["--key", "10-54:D"], ["--key", "161:L"]
    # swing を受けた後に3回攻撃して、ボスの HP も減らしておく(次の周で 10 に戻る所を見せる)
    first = walk_in + ["--key", "80:J", "--key", "101:J", "--key", "122:J"] + parry

    def shot(name, frame, keys):
        play(demo, saves, keys, {frame: name}, folder)
        (folder / f"{name}.txt").write_text(listing(saves), "utf-8")

    shot("hit", 135, first)
    shot("before", 340, first)
    shot("next", 400, first)  # 61・283・388歩目に当たる(166歩目は受け流す)
    shot("again", 5, [])
    shot("third", 295, walk_in)
    file = saves / "save.json"
    file.write_bytes(file.read_bytes()[:60])
    shot("broken", 5, [])


def compose_loop(folder):
    pages = []
    for i, (name, text) in enumerate(LOOP, 1):
        shot = Image.open(folder / f"{name}.png").convert("RGB")
        page = Image.new("RGB", SIZE, (24, 24, 28))
        page.paste(shot.resize((860, 860 * shot.height // shot.width), Image.LANCZOS), (10, 130))
        draw = ImageDraw.Draw(page)
        draw.text((120, 14), f"{i}/{len(LOOP)} {text}", font=font(32), fill=(255, 190, 90))
        draw.text((10, 90), "ゲームの画面", font=font(26), fill=(200, 200, 200))
        draw.text((890, 90), "セーブの置き場の中", font=font(26), fill=(200, 200, 200))
        draw.multiline_text((890, 140), (folder / f"{name}.txt").read_text("utf-8"), font=font(28), fill=(255, 255, 255), spacing=12)
        pages.append(page)
    return pages


def left_edge(shot):
    """自機の左端の x(自機の頭の高さの行で、壁の色でない最初の点)"""
    wall = shot.getpixel((2, 410))
    return next(x for x in range(shot.width) if shot.getpixel((x, 410)) != wall)


def main(name, rest):
    if name == "loop":
        run(capture_loop, compose_loop, "G.O.M.I 見本のボス戦の周回", rest)
        return
    scenes = {"chain": chain, "walk": walk, "evade": evade, "guard": guard, "boss": boss}
    if name == "miss":
        keys, shots = [], miss_shots()
    else:
        keys, shots = scenes[name]() if name in scenes else single(name)
    if name not in ("chain", "walk", "boss", "miss"):
        editor_stills.HOLD = 1.05

    def capture(folder):
        if name == "miss":
            return capture_miss(folder)
        with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="boss-") as work:
            project = ROOT / "samples/Demo" if name in ("evade", "guard", "boss") else quiet(work)
            play(project, folder / "saves", keys, {frame: str(frame) for frame, _ in shots}, folder)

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
            shot = shot.resize(((SIZE[1] - 76) * shot.width // shot.height, SIZE[1] - 76), Image.LANCZOS)
            page = Image.new("RGB", SIZE, (24, 24, 28))
            page.paste(shot, ((SIZE[0] - shot.width) // 2, 76))
            ImageDraw.Draw(page).text((120, 14), f"{i}/{len(shots)} {text}", font=font(34), fill=(255, 190, 90))
            pages.append(page)
        return pages

    run(capture, compose, "G.O.M.I 見本のボス戦", rest)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2:])
