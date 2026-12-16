"""Personal build (custom_rebuild.bat): the patch file with the mod plugins' sets, without the plugin service run.

The setup builds the game twice when a mod has an exlaunch plugin: once without the plugins' hooks, so that
tools/exefs_plugins.py can run each plugin's init in that exe and record what it hooks, and once more with the
recorded hooks (the `# Mod plugins` part exefs_plugins.py emit adds to the patch file). The hooks change which
functions the lift finds, the chunks are numbered (recomp/gen.py partition), so each of the two lifts writes every
chunk of main again and each build compiles all of them: over twenty minutes each.

The record depends on the plugin files and the game, not on the port's own patch table, so a rebuild after a change to
the table or to the C files can take the `# Mod plugins` part of the last build as it is. This tool does that when it
is safe:

  - every plugin file under --mods has a line in --status (build-cache/plugins.status) with the same content hash, and
    the status names no plugin that is gone;
  - the last patch file (--last, work/patches-plugins.txt) has a set for each accepted plugin and each plugin image
    it names is still there;
  - the built-in sets under each plugin's hook sites are the ones the status lists (a new built-in site under a
    hook changes how the two are ordered, which exefs_plugins.py emit decides).

Exit code 0: --out is --patches plus the last build's plugin part. 3: not reusable (the reason is printed);
the caller runs the two builds. No game data is read besides the plugin files' bytes for their hash.

Usage: reuse_plugins.py --mods DIR --patches FILE --last FILE --status FILE --out FILE
"""
import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from exefs_plugins import builtin_sites, fnv, plugin_files  # noqa: E402

MARK = '\n# Mod plugins (tools/exefs_plugins.py)\n'   # exefs_plugins.py emit


def reusable(mods, base, last, status):
    """(the plugin part of last, None), or (None, why it cannot be taken)."""
    if MARK not in last:
        return None, 'the last build had no plugin part'
    tail = last[last.index(MARK):]
    rows = {}
    for line in status.splitlines():
        f = line.split('\t')
        if len(f) >= 5:
            rows[f[0]] = f
    found = {}
    for mod, rel, f in plugin_files(mods):
        key = fnv(f'{mod}/{rel}'.encode())
        found[key] = f'{mod}/{rel}'
        row = rows.get(key)
        if not row:
            return None, f'{mod}/{rel} is a new plugin'
        if row[1] != fnv(f.read_bytes()):
            return None, f'{mod}/{rel} changed'
    gone = sorted(set(rows) - set(found))
    if gone:
        return None, f'a plugin of the last build is gone ({", ".join(gone)})'
    sets = set(re.findall(r'^set mod_([0-9a-f]{8}) ', tail, re.M))
    want = {k.lower() for k, row in rows.items() if row[2] == 'plugin'}
    if sets != want:
        return None, 'the last patch file and the plugin status name different plugins'
    for image in re.findall(r'^plugin \S+ \S+ \S+ "([^"]+)"', tail, re.M):
        if not Path(image).is_file():
            return None, f'the plugin image {image} is missing'
    builtin = builtin_sites(base)
    for key in sorted(want):
        sites = [int(a, 16) for a in re.findall(rf'^site mod_{key} main ([0-9a-f]+) ', tail, re.M)]
        over = sorted({b for a in sites for b in builtin.get(a, [])})
        listed = rows[key.upper()][3]
        if (','.join(over) or '-') != listed:
            return None, f'the built-in sets under {found[key.upper()]}\'s hooks changed ({listed} -> {",".join(over) or "-"})'
    return tail, None


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--mods', type=Path, required=True, help='the mods folder the plugins come from')
    ap.add_argument('--patches', type=Path, required=True, help='the patch file so far (work/patches-exefs.txt)')
    ap.add_argument('--last', type=Path, required=True, help="the last build's patch file with the plugins' sets")
    ap.add_argument('--status', type=Path, required=True, help='the plugin status file (build-cache/plugins.status)')
    ap.add_argument('--out', type=Path, required=True, help='the patch file with the plugins\' sets added')
    args = ap.parse_args()
    if not args.last.is_file() or not args.status.is_file():
        print('plugins: no record of an earlier build, the two builds are needed')
        return 3
    base = args.patches.read_text(encoding='utf-8')
    tail, why = reusable(args.mods, base, args.last.read_text(encoding='utf-8'),
                         args.status.read_text(encoding='utf-8'))
    if tail is None:
        print(f'plugins: the last record cannot be taken ({why}), the two builds are needed')
        return 3
    args.out.write_text(base + tail, encoding='utf-8')
    print(f'plugins: the last build\'s record is taken ({len(re.findall(r"^site mod_", tail, re.M))} hook sites)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
