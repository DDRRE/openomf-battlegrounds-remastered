"""Verify a separate, already installed 2.172 tree. Never installs or alters game data."""
import argparse
import hashlib
import json
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="directory containing Data and Engine")
    parser.add_argument("--data-only", action="store_true", help="check just the 65 data files")
    args = parser.parse_args()
    manifest = json.loads(Path(__file__).with_name("game-files-2172.json").read_text(encoding="utf-8"))
    failed = 0
    checked = 0
    for entry in manifest["files"]:
        name = entry["path"]
        if args.data_only and not name.startswith("Data/"):
            continue
        checked += 1
        path = args.root / name
        try:
            ok = path.stat().st_size == entry["size"]
            if ok:
                with path.open("rb") as f:
                    digest = hashlib.sha256()
                    for block in iter(lambda: f.read(1024 * 1024), b""):
                        digest.update(block)
                    ok = digest.hexdigest() == entry["sha256"]
        except OSError:
            ok = False
        if not ok:
            print(f"Missing or different: {name}")
            failed += 1
    print(f"{manifest['version']}  {checked - failed}/{checked} match")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
