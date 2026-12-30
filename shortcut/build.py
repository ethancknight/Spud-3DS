"""Makes spud.cia, the HOME Menu shortcut. You don't need this: the finished file
is included and doesn't change when the game does.

Usage: python3 build.py LIBS TOOLS
LIBS: a folder with 3dsx.ld, 3dsx_crt0.o, libctru.a and libgcc.a, and libctru's headers in include
TOOLS: a folder with makerom and bannertool
Also needs arm-none-eabi-gcc and Pillow.
"""
import os
import subprocess
import sys
import tempfile
import wave

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
MESSAGES = {
    "no_game": "spud.3dsx isn't in /3ds/spud/ on the SD card.\n\nCopy the 3ds folder to the SD card again.",
    "no_launcher": "The Homebrew Launcher isn't on your HOME Menu.\n\nInstall Homebrew_Launcher.cia first.",
    "no_answer": "Luma3DS didn't answer.\n\nMake sure Luma3DS is up to date.",
}
FLAGS = ("-Os -Wall -Wextra -march=armv6k+fp -mtune=mpcore -mfloat-abi=hard -mtp=soft -mword-relocations -ffunction-sections "
         "-fdata-sections -fno-builtin -fno-tree-loop-distribute-patterns -D__3DS__").split()


def spud(size):
    """A sprouting potato, drawn large and shrunk."""
    k = 8
    art = Image.new("RGBA", (48 * k, 48 * k))
    d = ImageDraw.Draw(art)
    line, skin, light, dark, leaf = (58, 34, 20), (196, 142, 84), (222, 176, 116), (156, 104, 58), (104, 176, 72)
    d.line([(25 * k, 14 * k), (24 * k, 7 * k)], line, 3 * k)
    for box, turn in (((0, 0, 13, 7), 28), ((0, 0, 11, 6), -32)):
        sprout = Image.new("RGBA", (16 * k, 16 * k))
        s = ImageDraw.Draw(sprout)
        w, h = box[2] * k, box[3] * k
        s.ellipse([(16 * k - w) // 2, (16 * k - h) // 2, (16 * k + w) // 2, (16 * k + h) // 2], leaf, line, k + 2)
        sprout = sprout.rotate(turn, Image.BICUBIC)
        art.alpha_composite(sprout, ((21 if turn > 0 else 11) * k, (0 if turn > 0 else 1) * k))
    body = Image.new("L", art.size)
    b = ImageDraw.Draw(body)
    for x, y, r in ((18, 32, 12), (24, 27, 13), (31, 30, 13), (26, 34, 11)):
        b.ellipse([(x - r) * k, (y - r) * k, (x + r) * k, (y + r) * k], 255)
    body = body.filter(ImageFilter.GaussianBlur(2 * k)).point(lambda v: 255 if v > 128 else 0)
    edge = body.filter(ImageFilter.MaxFilter(2 * k + 1))
    art.paste(line, (0, 0), edge)
    art.paste(dark, (0, 0), body)
    lit = Image.new("L", art.size)
    lit.paste(body, (-2 * k, -2 * k))
    art.paste(skin, (0, 0), Image.composite(lit, Image.new("L", art.size), body))
    d.ellipse([13 * k, 19 * k, 21 * k, 25 * k], light)
    for x, y in ((31, 21), (36, 30), (17, 36), (27, 38), (25, 28)):
        d.arc([(x - 2) * k, (y - 2) * k, (x + 2) * k, (y + 1) * k], 200, 350, line, k)
    return art.resize((size, size), Image.LANCZOS)


def font(size):
    for name in ("DejaVuSans-Bold.ttf", "arialbd.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def icon():
    art = Image.new("RGBA", (48, 48), (46, 56, 74, 255))
    ImageDraw.Draw(art).ellipse([5, 7, 43, 45], (72, 88, 112))
    art.alpha_composite(spud(44), (2, 2))
    return art


def banner():
    art = Image.new("RGBA", (256, 128))
    art.alpha_composite(spud(112), (8, 8))
    d = ImageDraw.Draw(art)
    d.text((124, 62), "SPUD", (250, 240, 220), font(42), "lm", stroke_width=4, stroke_fill=(58, 34, 20))
    return art


def message(text):
    page = Image.new("1", (400, 240))
    d = ImageDraw.Draw(page)
    d.fontmode = "1"
    d.text((30, 50), "Can't start Spud", 1, font(20))
    d.multiline_text((30, 95), text, 1, font(12), spacing=5)
    d.text((30, 200), "Press START to quit", 1, font(12))
    return page.tobytes()


def main(libs, tools):
    run = lambda *command: subprocess.run([str(c) for c in command], check=True)
    with tempfile.TemporaryDirectory() as temp:
        at = lambda name: os.path.join(temp, name)
        with open(at("messages.c"), "w") as out:
            for name, text in MESSAGES.items():
                out.write("const unsigned char %s[] = {%s};\n" % (name, ",".join(map(str, message(text)))))
        run("arm-none-eabi-gcc", *FLAGS, "-isystem", os.path.join(libs, "include"), "-nostdlib", "-nostartfiles", "-T", os.path.join(libs, "3dsx.ld"),
            "-Wl,-d,--emit-relocs,--use-blx,--gc-sections", os.path.join(libs, "3dsx_crt0.o"), os.path.join(HERE, "main.c"),
            os.path.join(HERE, "small.c"), at("messages.c"), os.path.join(libs, "libctru.a"), os.path.join(libs, "libgcc.a"), "-o", at("spud.elf"))
        icon().convert("RGB").save(at("icon.png"))
        banner().save(at("banner.png"))
        with wave.open(at("quiet.wav"), "wb") as sound:
            sound.setparams((1, 2, 22050, 0, "NONE", None))
            sound.writeframes(bytes(2 * 22050))
        run(os.path.join(tools, "bannertool"), "makesmdh", "-s", "Spud", "-l", "Spud", "-p", "Personal build", "-i", at("icon.png"), "-o", at("spud.icn"))
        run(os.path.join(tools, "bannertool"), "makebanner", "-i", at("banner.png"), "-a", at("quiet.wav"), "-o", at("spud.bnr"))
        run(os.path.join(tools, "makerom"), "-f", "cia", "-target", "t", "-exefslogo", "-o", os.path.join(HERE, "spud.cia"), "-elf", at("spud.elf"),
            "-rsf", os.path.join(HERE, "spud.rsf"), "-icon", at("spud.icn"), "-banner", at("spud.bnr"))
        if os.environ.get("KEEP"):
            run("cp", "-r", temp + "/.", os.environ["KEEP"])


if __name__ == "__main__":
    main(*sys.argv[1:3])
