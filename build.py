#!/usr/bin/env python3
"""Build a private copy and exercise its input adapter without opening USB."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess as sp
import tempfile

ROOT = Path(__file__).resolve().parent
COMMON = Path.home() / "Library/Application Support/Steam/steamapps/common"


def run(*args, **kwargs):
    sp.run(args, check=True, **kwargs)


def verify(path, expected):
    if path.is_symlink() or hashlib.sha256(path.read_bytes()).hexdigest() != expected:
        raise SystemExit(f"Unsupported or modified {path.name}. Check the game's version.")


def sign(path):
    run("codesign", "--force", "-s", "-", path)


def build(key, source):
    adapter = ROOT / "adapters" / key
    profile = json.loads((adapter / "profile.json").read_text())
    source = (source or COMMON / profile["app"]).resolve()
    plugin = Path("PlugIns") / profile["plugin"]
    level = Path("Resources/Data/level0")
    output = ROOT / "build" / key
    if output.exists():
        raise SystemExit(f"Move {output} aside before rebuilding.")
    if not (source / "Contents" / "MacOS" / profile["executable"]).is_file():
        raise SystemExit("Game not found. Use --app with the path to your Steam .app.")
    verify(source / "Contents" / level, profile["level_sha256"])
    verify(source / "Contents" / plugin, profile["plugin_sha256"])
    run("sh", "libusb.sh", cwd=ROOT)
    usb = ROOT / "build/usb"
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as tmp:
        work = Path(tmp)
        app = work / "Receiver.app"
        run("cp", "-cR", source, app)
        c = app / "Contents"
        engine = c / "Frameworks/UnityPlayer.dylib"
        executable = c / "MacOS" / profile["executable"]
        target = c / plugin
        for path in (c / level, target, executable, c / "Info.plist", c / "Resources/steam_appid.txt"):
            if path.resolve() != path or not path.resolve().is_relative_to(app):
                raise SystemExit(f"Unexpected link in the game copy at {path.name}")
        verify(c / level, profile["level_sha256"])
        data = bytearray((c / level).read_bytes())
        for edit in profile["changes"]:
            if data[edit["offset"]] != edit["from"]:
                raise SystemExit("Unexpected setting for " + edit["field"])
            data[edit["offset"]] = edit["to"]
        (c / level).write_bytes(data)
        run("plutil", "-replace", "CFBundleIdentifier", "-string",
            "local.x360usb." + key, c / "Info.plist")
        for path in (work, c / "Resources"):
            (path / "steam_appid.txt").write_text(profile["steam_id"])
        (c / "MacOS/steam_appid.txt").symlink_to("../Resources/steam_appid.txt")

        cc = ["clang++", "-std=c++17", "-Wall", "-O2", "-fvisibility=hidden",
              "-I", ROOT / "src", "-I", ROOT / "vendor", "-I", usb / "include/libusb-1.0"]
        libs = [usb / "lib/libusb-1.0.a", "-framework", "IOKit", "-framework",
                "CoreFoundation", "-framework", "Security"]
        flags = ["-bundle"]
        if profile["reexport"]:
            original = target.with_name("Original.dylib")
            if original.exists():
                raise SystemExit("The game already contains a wrapped library.")
            target.rename(original)
            run("install_name_tool", "-id", "@loader_path/Original.dylib", original)
            sign(original)
            flags = ["-dynamiclib", "-fobjc-arc", "-install_name", "@loader_path/" + target.name,
                     "-Xlinker", "-reexport_library", "-Xlinker", original,
                     "-framework", "Foundation", "-framework", "GameController"]
            (work / "Original.dylib").symlink_to(original.relative_to(work))
            run(*cc, *flags, "-DREPLAY_ONLY", adapter / profile["source"], *libs,
                "-o", work / "Replay.dylib")
        else:
            (work / target.name).symlink_to(target.relative_to(work))
        run(*cc, *flags, adapter / profile["source"], *libs, "-o", target)
        sign(target)
        if not profile["reexport"]:
            sign(target.parents[2])
        run(*cc, adapter / "test.cpp", *libs, "-o", work / "test")
        with (ROOT / "tests/pads.txt").open() as stream:
            run("./test", cwd=work, stdin=stream)
        run(*cc, '-DADAPTER_PATH="' + profile["plugin"] + '"', ROOT / "src/main.cpp",
            engine, "-o", executable)
        sign(app)
        run("codesign", "--verify", "--strict", app)
        run(executable, "--check-plugin")
        work.rename(output)
    print(f"Ready. Quit Steam, then run ./play {key}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("adapter", choices=sorted(p.name for p in (ROOT / "adapters").iterdir()
                                                if (p / "profile.json").is_file()))
    parser.add_argument("--app", type=Path)
    args = parser.parse_args()
    build(args.adapter, args.app)
