#!/usr/bin/env python3
"""Makes the Android files from your copy of TMNT (PC, 2003): the game code (tmnt_code.so), the executable and the data
files. Same flow as tools/make_vita_files.py, but the game code is compiled for arm64 Android, and the movies stay as they
are (the phone plays them in software, no conversion needed).

    python3 tools/make_android_files.py GAME_FOLDER OUT_FOLDER

GAME_FOLDER is the installed game (or what innoextract wrote); it must hold TMNT_EN.EXE. Copy OUT_FOLDER to the device
(anywhere) and pick it in the app's folder selector, or push it into Android/data/org.tmnt2003.port/files/ (see the
README). Needs Python 3.8+ with pefile and capstone (tools/vita_code/requirements.txt) and LLVM (clang and ld.lld) or
Zig. Nothing of the game leaves your computer.

    python3 tools/make_android_files.py --code-only OUT_FOLDER

(developers) only compiles recomp/out/c into OUT_FOLDER/tmnt_code.so; flags after the folder go to the compiler.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_vita_files as mv

ANDROID_FOLDER = "Android/data/org.tmnt2003.port/files/"
# The Android ABI: arm64 (every 64-bit phone, and the only ABI the APK ships). Plain AAPCS64, no libc and no system
# headers: rt/code_so.c links the module to the runtime by hand. Enum size stays the platform default (int), as the
# runtime is compiled, so the structures shared with tmnt_code.so lay out the same on both sides.
ANDROID_CFLAGS = ["--target=aarch64-linux-gnu", "-march=armv8-a", "-std=gnu11",
                  "-O2", "-fno-strict-aliasing", "-fno-unroll-loops", "-fPIC", "-fvisibility=hidden", "-w", "-nostdinc",
                  "-DGUEST_GENERATED_STACK_GUARD=0", "-DGUEST_GPR_LOCAL=1", "-DGUEST_X87_LOCAL=1", "-DGUEST_MEMBASE_LOCAL=1",
                  "-DGUEST_FLAGS_LOCAL=1"]


def build_code(out_dir, extra_flags=(), src_dir=None, obj_dir=None):
    mv.build_code(out_dir, extra_flags, src_dir, obj_dir, cflags=ANDROID_CFLAGS)


def make_android_files(game, out, work=None):
    """Everything: check, translate (into work, or recomp/out), compile, copy. Raises mv.BuildError."""
    mv.progress(0.0, "Checking the game")
    exe = mv.check_game(game)
    os.makedirs(out, exist_ok=True)
    recomp_out = os.path.join(work, "recomp") if work else os.path.join(mv.ROOT, "recomp", "out")
    mv.translate(exe, recomp_out)
    build_code(out, src_dir=os.path.join(recomp_out, "c"), obj_dir=os.path.join(work, "obj") if work else None)
    mv.copy_data(exe, out)
    mv.progress(1.0, "Done")
    mv.log("\nDone. Copy everything in %s to %s on the device (see the README)." % (out, ANDROID_FOLDER))


def main(argv):
    try:
        if len(argv) >= 2 and argv[0] == "--code-only":
            os.makedirs(argv[1], exist_ok=True)
            build_code(os.path.abspath(argv[1]), argv[2:])
            return
        if len(argv) != 2:
            print(__doc__)
            sys.exit(2)
        make_android_files(*(os.path.abspath(a) for a in argv))
    except mv.BuildError as e:
        print("\nError: %s" % e, file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main(sys.argv[1:])
