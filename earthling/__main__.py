import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

from . import convert, gfx, ines, pack, world

ENGINE = Path(__file__).resolve().parent.parent / "engine"


def load(path):
    rom = ines.parse(Path(path).read_bytes())
    ines.check_supported(rom)
    return rom


def find_lcc(gbdk):
    home = gbdk or os.environ.get("GBDK_HOME")
    found = shutil.which(str(Path(home) / "bin" / "lcc") if home else "lcc")
    if not found:
        raise RuntimeError("GBDK-2020 not found: pass --gbdk or set GBDK_HOME")
    return found


def compile_engine(lcc, out_dir):
    out_dir.mkdir(parents=True, exist_ok=True)
    target = out_dir / "engine.gb"
    subprocess.run(
        [lcc, "-msm83:gb", "-Wa-l", "-Wm-yC", "-Wm-yt0x1B", "-Wm-ya1",
         f"-Wm-yo{pack.PACK_BANK}", "-Wm-ynEARTHLING", "-o", str(target),
         *map(str, sorted(ENGINE.glob("*.c")))], check=True)
    return target.read_bytes()


def cmd_inspect(args):
    rom = load(args.rom)
    print(f"format : {'NES 2.0' if rom.nes2 else 'iNES'}, mapper {rom.mapper}")
    print(f"PRG    : {len(rom.prg) // 1024} KiB")
    print(f"CHR    : {len(rom.chr) // 1024} KiB ({len(rom.chr) // 16} tiles)")
    print(f"SHA-1  : {rom.sha1} (PRG+CHR, header excluded)")
    print(f"dump   : {world.SUPPORTED.get(rom.sha1, 'not supported by build')}")


def cmd_sheet(args):
    rom = load(args.rom)
    Path(args.output).write_bytes(
        gfx.tile_sheet_png(gfx.nes_to_gb_tiles(rom.chr)))
    print(f"wrote {args.output}")


def cmd_build(args):
    rom = load(args.rom)
    print(f"source: {world.check_supported(rom)}")
    output = Path(args.output)
    engine = compile_engine(find_lcc(args.gbdk), output.parent / "engine")
    image = pack.link(engine, pack.build(convert.assets(rom, args.soft_flashes)))
    output.write_bytes(image)
    print(f"wrote {output} ({len(image) // 1024} KiB)")


def main(argv=None):
    parser = argparse.ArgumentParser(prog="earthling", description="Convert your own NES dump into a Game Boy Color ROM.")
    sub = parser.add_subparsers(required=True)
    for name, func, text in (
            ("inspect", cmd_inspect, "describe a ROM"),
            ("sheet", cmd_sheet, "export every CHR tile to a PNG"),
            ("build", cmd_build, "build the Game Boy Color ROM")):
        p = sub.add_parser(name, help=text)
        p.set_defaults(func=func)
        p.add_argument("rom", help="your own .nes dump")
        if name == "sheet":
            p.add_argument("-o", "--output", default="tiles.png")
        if name == "build":
            p.add_argument("-o", "--output", default="build/earthling.gbc")
            p.add_argument("--gbdk", help="GBDK-2020 directory")
            p.add_argument("--soft-flashes", action="store_true",
                           help="slow, pale tints in place of the original's full-screen flashes")
    args = parser.parse_args(argv)
    try:
        args.func(args)
    except (ValueError, RuntimeError, OSError,
            subprocess.CalledProcessError) as error:
        sys.exit(f"error: {error}")


if __name__ == "__main__":
    main()
