#!/usr/bin/env python3
"""Create the first-install macOS Data seed with the board's own Data volume UUID.

unixnu's runtime calls [payload.runtime] data_seed_tool with (OS image, output, --gib N)
and make-macos-data-seed.py gives the new APFS volume a random UUID. The payload that
unixnu then builds hands the UUID from board.toml [payload.adt] root_match_volume_uuid to
the kernel as /chosen/root-matching (and, through the ADT tool path, as boot-uuid and
apfs-preboot-uuid). With a random seed UUID those disagree and the kernel waits for a root
device that never appears, so this wrapper forwards every argument and pins --volume-uuid to
the UUID board.toml hands off. bind_seed then finds the compiled configuration already equal
to the seed and the kernel, the seed and the device tree stay in agreement.
"""
import subprocess
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CORE = ROOT / 'scripts/make-macos-data-seed.py'


def board_path(root):
    # In the build tree kits/tb371fc is a link to the device package, so its parent's parent is
    # the device repository. resolve() follows it on every platform (Windows normalises ".."
    # lexically, so a joined kits/tb371fc/../.. path would stop at the tree).
    candidates = []
    kit = root / 'kits/tb371fc'
    if kit.exists():
        candidates.append(kit.resolve().parent.parent / 'board.toml')
    candidates += [root / 'board.toml'] + [parent / 'board.toml' for parent in root.parents]
    for candidate in candidates:
        if candidate.is_file():
            return candidate.resolve()
    raise SystemExit(f'make-tb371fc-data-seed: no board.toml above {root}')


def volume_uuid(root):
    board = tomllib.loads(board_path(root).read_text(encoding='utf-8'))
    profile = root.parent.parent.name
    overrides = board.get('os_overrides', {})
    adt = dict(board.get('payload', {}).get('adt', {}))
    adt.update(overrides.get(profile, {}).get('payload', {}).get('adt', {}))
    value = adt.get('root_match_volume_uuid')
    if not value:
        raise SystemExit(f'make-tb371fc-data-seed: {profile}: [payload.adt] has no root_match_volume_uuid')
    return str(value), profile


def main(argv):
    if not CORE.is_file():
        raise SystemExit(f'make-tb371fc-data-seed: {CORE} missing (run from the unixnu build tree)')
    if any(item == '--volume-uuid' or item.startswith('--volume-uuid=') for item in argv):
        return subprocess.run([sys.executable, str(CORE), *argv], check=True).returncode
    uuid, profile = volume_uuid(ROOT)
    print(f'make-tb371fc-data-seed: {profile}: Data volume UUID {uuid.upper()}', file=sys.stderr)
    return subprocess.run([sys.executable, str(CORE), *argv, '--volume-uuid', uuid], check=True).returncode


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
