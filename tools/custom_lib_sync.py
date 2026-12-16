"""Personal build (custom_lib.bat): unpack the runtime's source, and put a library built from it into the kit.

  custom_lib_sync.py unpack ZIP DIR      DIR is emptied, then ZIP (runtime/...) is extracted into it
  custom_lib_sync.py install SRC LIB KIT the library LIB built from SRC (a runtime/ folder) goes to KIT (the kit's
                                         runtime/ folder) with what must match it there: every header (.h, .inc) and
                                         the install-side sources (build_game.py INSTALL_SIDE), which the game build
                                         compiles against the library. The library the kit came with is kept once as
                                         libtotkrt-0.5.3-release.a.

The library is built outside the kit (build_game.py --make-runtime-lib --runtime SRC) and installed only when that
worked: headers of one version beside a library of another give install-side objects that disagree with it about
struct layouts and text ids, and nothing reports it. The game build keeps reading the kit's runtime/ folder, so the
compile commands of the generated chunks stay as they are and Ninja does not compile them again.
"""
import shutil
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_game  # noqa: E402

KEPT = 'libtotkrt-0.5.3-release.a'


def unpack(zip_path, dst):
    dst = Path(dst)
    if dst.exists():
        shutil.rmtree(dst)   # a source the zip no longer has must not be compiled (build_game.py runtime_sources globs)
    dst.mkdir(parents=True)
    with zipfile.ZipFile(zip_path) as z:
        z.extractall(dst)
        print(f'{len(z.namelist())} entries into {dst}')


def install(src, lib, kit):
    src, lib, kit = Path(src), Path(lib), Path(kit)
    missing = sorted(n for n in build_game.INSTALL_SIDE if not (src / n).is_file())
    if missing:
        sys.exit(f'{src} lacks the install-side sources {", ".join(missing)}')
    if not (kit / KEPT).exists():
        shutil.copy2(kit / build_game.LIB_NAME, kit / KEPT)
    n = 0
    for p in sorted(src.rglob('*')):
        if p.is_file() and (p.suffix in ('.h', '.inc') or (p.parent == src and p.name in build_game.INSTALL_SIDE)):
            to = kit / p.relative_to(src)
            to.parent.mkdir(parents=True, exist_ok=True)
            if not to.is_file() or to.read_bytes() != p.read_bytes():
                shutil.copyfile(p, to)
                n += 1
    shutil.copyfile(lib, kit / build_game.LIB_NAME)
    print(f'{build_game.LIB_NAME} ({lib.stat().st_size >> 20} MiB) and {n} changed headers and install-side sources into {kit}')


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'unpack':
        unpack(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 5 and sys.argv[1] == 'install':
        install(sys.argv[2], sys.argv[3], sys.argv[4])
    else:
        sys.exit(__doc__)
