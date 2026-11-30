#!/usr/bin/env python3
import argparse
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path
ROOT = Path(__file__).resolve().parent
SDK = ROOT / "sources/Externals/pico-sdk"

def load_env():
    path = ROOT / ".env"
    if not path.exists():
        return
    for line in path.read_text().splitlines():
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        value = value.strip().strip("\"'")
        os.environ.setdefault(key.strip(), value)

def run(cmd, cwd=ROOT):
    subprocess.run(cmd, cwd=cwd, check=True)

def step(name, cmd, cwd=ROOT, ignore_error=False):
    print(f"  {name}...", end="", flush=True)
    start = time.monotonic()
    result = subprocess.run(
        cmd,
        cwd=cwd,
        check=False,
    )
    elapsed = time.monotonic() - start
    if result.returncode and not ignore_error:
        print(f"🛑  EXECUTION FAILED ({elapsed:.1f}s)")
        exit(1)
    print(f" {'FAILED' if result.returncode else 'OK'} ({elapsed:.1f}s)")

def prebuild(args):
    print("\nPrebuild")
    fonts = ROOT / "tools/fonts"
    boot_font = ROOT / "sources/Adapters/copingTracker/bootloader/bl_font.generated.h"
    step("Generating font data", [sys.executable, "import.py"], fonts)
    with boot_font.open("w") as f:
        subprocess.run(
            [sys.executable, "font_bootloader.py"],
            cwd=fonts,
            stdout=f,
            check=True,
        )
    if args.ci or not (ROOT / "TODO.md").exists():
        print("  Updating changelog... SKIPPED (CI build or no local TODO.md)")
    else:
        step(
            "Updating changelog",
            [
                sys.executable,
                "tools/manual/update-changelog.py",
                "TODO.md",
                "tools/manual/raw_data/changelog.copingDoc",
                "sources/Foundation/Constants/Version.h",
            ],
        )
    gm = [sys.executable, "-m", "ctsb_converter"]
    if args.minimal_gm:
        gm.append("--minimal-gm")
    gm += [
        os.environ["GM_SF2_FILE"],
        "../../sources/Application/Instruments",
    ]
    step("Generating GM bank", gm, ROOT / "tools/sf2converter")
    if not args.ci:
        step("Formatting source", ["bash", "format.sh"], ignore_error=True)
    step(
        "Generating stack wavetables",
        [
            sys.executable,
            "tools/wavetable_generator/wavetable_generator.py",
            "sources/Application/Instruments/StackInstrument/StackWavetables.generated.h",
        ],
    )
    step(
        "Converting documentation",
        [
            sys.executable,
            "tools/manual/raw_data/convert-documentation.py",
            "tools/manual/raw_data/Documentation.rc",
            "sources/Foundation/Constants/Documentation.generated.h",
        ],
    )
    step(
        "Generating command help",
        [
            sys.executable,
            "tools/manual/raw_data/convert-commandhelp.py",
            "tools/manual/raw_data/Commands.copingDoc",
            "sources/Application/Utils/CommandHelp.generated.h",
        ],
    )
    step(
        "Generating context legends",
        [
            sys.executable,
            "tools/manual/raw_data/convert-contextlegends.py",
            "tools/manual/raw_data/ContextLegends.copingDoc",
            "sources/Application/Utils/ContextLegend.generated.h",
        ],
    )
    if args.manual:
        step(
            "Building HTML manual",
            [
                sys.executable,
                "tools/manual/webapp/build_webapp.py",
            ],
        )
    step(
        "Generating LSDJ drum kits",
        [
            sys.executable,
            "tools/lsdj_kits/split_kit.py",
            "--bpm", "80",
            "--threshold", "5",
            "--names", "tools/lsdj_kits/kits.txt",
            "tools/lsdj_kits/kits.wav",
            "sources/Application/Instruments/LSDJKitInstrument/LSDJKits.generated.h",
        ],
    )


def main():
    load_env()
    parser = argparse.ArgumentParser()
    parser.add_argument("--quick", action="store_true")
    parser.add_argument("--pre", action="store_true")
    parser.add_argument("--bootloader", action="store_true")
    parser.add_argument("--host", action="store_true")
    parser.add_argument(
        "--chip",
        choices=["rp2040", "rp2350"],
        default="rp2040",
        help="chip to build the device firmware for (rp2350 has no bootloader and builds in build-rp2350)",
    )
    parser.add_argument("--minimal-gm", action="store_true")
    parser.add_argument(
        "--manual",
        action="store_true",
        help="also regenerate tools/manual/webapp/index.html",
    )
    parser.add_argument("--build-only", action="store_true")
    parser.add_argument(
        "--ci",
        action="store_true",
        help="non-interactive build: in-repo defaults, no changelog/format/upload/run, patches boot2",
    )
    parser.add_argument("-j", "--jobs", type=int, default=None)
    args = parser.parse_args()
    # the rp2350 needs its own toolchain file (cortex-m33), the rp2040 one would build the wrong cpu
    toolchain_var = "PICO_RP2350_TOOLCHAIN_FILE" if args.chip == "rp2350" else "PICO_TOOLCHAIN_FILE"
    if args.jobs is None:
        args.jobs = (os.cpu_count() or 2) if args.ci else 8
    if args.ci:
        args.build_only = True
        os.environ.setdefault(
            "GM_SF2_FILE", str(ROOT / "tools/sf2converter/TimGM6mb.sf2")
        )
        os.environ.setdefault(
            toolchain_var, str(ROOT / f"sources/toolchain-{args.chip}.cmake")
        )
        # The SDK builds its host tool pioasm with the runner's own compiler (a recent GCC), and the pioasm
        # sources miss <cstdint> (uint8_t). The SDK configures that build itself, CXXFLAGS reaches it.
        cxxflags = os.environ.get("CXXFLAGS", "")
        if "cstdint" not in cxxflags:
            os.environ["CXXFLAGS"] = f"{cxxflags} -include cstdint".strip()
    if args.host and args.bootloader:
        parser.error("--host and --bootloader are mutually exclusive")
    if args.chip == "rp2350" and (args.bootloader or args.host):
        parser.error("--chip rp2350 has no bootloader and no host build")
    rp2350 = args.chip == "rp2350"
    build_dir = "build-rp2350" if rp2350 else "build"
    start = time.monotonic()
    try:
        if not args.quick:
            if not os.environ.get("GM_SF2_FILE"):
                parser.error("GM_SF2_FILE is required")
            prebuild(args)
        if args.pre:
            return 0
        if args.host:
            if not args.quick:
                host_cfg = ["cmake", "-S", "sources/Adapters/Host", "-B", "build-host"]
                if args.ci:
                    host_cfg += ["-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release"]
                else:
                    host_cfg += ["-DCMAKE_C_FLAGS=-w", "-DCMAKE_CXX_FLAGS=-w"]
                step("Configuring host", host_cfg)
            step(
                "Building host",
                ["cmake", "--build", "build-host", f"-j{args.jobs}"],
            )
            if not args.build_only:
                step(
                    "Running host",
                    ["./build-host/main/copingTracker"],
                )
        else:
            toolchain = os.environ.get(toolchain_var)
            if not args.quick and not toolchain:
                parser.error(f"{toolchain_var} is required")
            if not args.quick:
                device_cfg = [
                    "cmake",
                    "-S", "sources",
                    "-B", build_dir,
                    f"-DPICO_SDK_PATH={SDK}",
                    f"-DCMAKE_TOOLCHAIN_FILE={toolchain}",
                    f"-DTARGET_CHIP={args.chip}",
                ]
                if args.ci:
                    device_cfg += ["-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release"]
                step("Configuring device", device_cfg)
            target = "PatchBay" if args.bootloader else None
            build = ["cmake", "--build", build_dir]
            if target:
                build += ["--target", target]
            build += [f"-j{args.jobs}"]
            step(
                "Building bootloader" if args.bootloader else "Building firmware",
                build,
            )
            if args.bootloader:
                uf2 = "build/Adapters/copingTracker/bootloader/PatchBay.uf2"
            else:
                uf2 = f"{build_dir}/Adapters/copingTracker/main/copingTracker.uf2"
                # the boot2 patch is for the rp2040 bootloader scheme, the rp2350 has no boot2
                if not rp2350 and (not args.build_only or args.ci):
                    patched = ROOT / f"{build_dir}/Adapters/copingTracker/main/copingTracker.patched.uf2"
                    shutil.copyfile(ROOT / uf2, patched)
                    step(
                        "Patching boot2",
                        [
                            sys.executable,
                            "tools/uf2tools/patch_boot2_uf2.py",
                            str(patched),
                        ],
                    )
                    uf2 = str(patched.relative_to(ROOT))
            if not args.build_only:
                step("Uploading", ["picotool", "load", uf2])
                step("Rebooting", ["picotool", "reboot"])
        print(f"\n✔️  Complete ({time.monotonic() - start:.1f}s)")
    except subprocess.CalledProcessError as e:
        print(f"\n❌  Command failed ({e.returncode})", file=sys.stderr)
        return e.returncode

if __name__ == "__main__":
    sys.exit(main())