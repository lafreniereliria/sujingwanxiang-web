#!/usr/bin/env python3
"""Build and run native AgentPet tests using compiler tools and PlatformIO's LVGL sources."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    firmware = Path(__file__).resolve().parents[1] / "firmware"
    os.chdir(firmware)
    suites = {f.stem: f for f in Path("tests").glob("*.cpp")}
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("suites", nargs="*", help="default: drawer swipe; available: " + ", ".join(sorted(suites)))
    parser.add_argument("-j", type=int, default=min(os.cpu_count() or 2, 6), help="parallel compile jobs")
    parser.add_argument("--library", action="store_true", help="Build native LVGL and font archive for check_queue/check_gravity")
    args = parser.parse_args()
    names = args.suites or ["drawer", "swipe"]
    if args.j < 1 or any(n not in suites for n in names):
        parser.error("Expected a positive job count and suite names from --help")

    lvgl = Path(".pio/libdeps/waveshare_esp32s3_35b/lvgl")
    if not (lvgl / "lvgl.h").is_file() or not (lvgl / "src").is_dir():
        parser.error("Missing LVGL. Run 'pio run -d firmware' from the project root first.")
    cc = os.getenv("CC", "cc")
    cxx = os.getenv("CXX", "c++")
    if not all(shutil.which(cmd) for cmd in (cc, cxx)):
        parser.error("Install a native C and C++17 compiler (macOS: xcode-select --install).")
    flags = ["-O1", "-DLV_CONF_INCLUDE_SIMPLE", "-Iinclude", "-Isrc", "-I" + str(lvgl)]
    c = sorted((lvgl / "src").rglob("*.c")) + sorted(Path("src/generated").glob("*.c"))
    cpp = sorted(Path("src").glob("ui_*.cpp"))
    print(f"Building {len(c)} C and {len(cpp)} C++ sources with {args.j} jobs", flush=True)
    with tempfile.TemporaryDirectory(prefix="ui-", dir=".pio") as folder:
        def compile_one(source):
            obj = Path(folder) / (source.as_posix().replace("/", "_") + ".o")
            driver = [cc, "-std=gnu11"] if source.suffix == ".c" else [cxx, "-std=c++17"]
            subprocess.run([*driver, *flags, "-c", source, "-o", obj], check=True)
            return obj

        with ThreadPoolExecutor(max_workers=args.j) as workers:
            objects = list(workers.map(compile_one, c if args.library else c + cpp))
        if args.library:
            archive = Path(folder) / "host-lvgl.a"
            subprocess.run([os.getenv("AR", "ar"), "rcs", archive, *objects], check=True)
            archive.replace(".pio/host-lvgl.a")
            return
        for name in names:
            print(f"Running {name}", flush=True)
            binary = Path(folder) / name
            subprocess.run([cxx, "-std=c++17", *flags, suites[name], *objects, "-lm", "-o", binary], check=True)
            subprocess.run([binary], check=True)
    print(f"PASS: {len(names)} suites. Framebuffers, if generated, are in firmware/.pio/.")


if __name__ == "__main__":
    main()
