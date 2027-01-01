#!/usr/bin/env python3
"""Rebuild the cumulative delta archive from local English disc/final trees.

Needs bsdiff4 from launcher/requirements.txt. No full game files are bundled.
Every final file and every delta round trip is checked before publication.
"""
from concurrent.futures import ProcessPoolExecutor
import argparse
import hashlib
import io
import json
from pathlib import Path
import sys
import zipfile

LAUNCHER = Path(__file__).resolve().parents[2] / "launcher"
sys.path.insert(0, str(LAUNCHER))
from patching import PATCH_NAME, UPGRADE_SOURCE, bundle_names, matches, validate_bundle


def build_entry(args):
    import bsdiff4
    index, item, source_item, disc, patched = args
    original = (disc / item["path"]).read_bytes()
    final = (patched / item["path"]).read_bytes()
    if source_item and not matches(original, source_item):
        raise ValueError(f"Source tree does not match its stock manifest: {item['path']}")
    if not matches(final, item):
        raise ValueError(f"Final tree does not match the official manifest: {item['path']}")
    entry = dict(item, source_size=len(original), source_sha256=hashlib.sha256(original).hexdigest())
    delta = None
    if original != final:
        delta = bsdiff4.diff(original, final)
        if bsdiff4.patch(original, delta) != final:
            raise ValueError(f"Delta round trip failed: {item['path']}")
        entry.update(delta=f"deltas/{index:03d}.bsdiff", delta_size=len(delta),
                     delta_sha256=hashlib.sha256(delta).hexdigest())
    return entry, delta


def write_member(archive, name, data):
    # Fix timestamps, permissions, order and JSON formatting for reproducibility.
    info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
    info.create_system = 3
    info.external_attr = 0o100644 << 16
    archive.writestr(info, data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("disc", type=Path, help="Unmodified English source installation")
    parser.add_argument("patched", type=Path, help="Verified target tree from the retail patch chain")
    parser.add_argument("--source-version", choices=("2.090", UPGRADE_SOURCE), default="2.090")
    parser.add_argument("--resources", type=Path, default=LAUNCHER)
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()
    target = json.loads((args.resources / "game-files.json").read_text())
    if not target["files"]:
        parser.error("A complete English target manifest is required")
    descriptor_name, patch_name = bundle_names(args.source_version, target["version"])
    if args.source_version == UPGRADE_SOURCE:
        legacy = json.loads((args.resources / "game-files-2123.json").read_text(encoding="utf-8"))
        if legacy.get("version") != UPGRADE_SOURCE:
            parser.error("A complete English 2.123 source manifest is required")
        source = {item["path"]: item for item in legacy["files"]}
    elif target["version"] != "2.123":
        # The already-pinned 2.123 bundle identifies the exact English disc input.
        pinned = json.loads((LAUNCHER / "cumulative-patch.json").read_text(encoding="utf-8"))
        bundle = (LAUNCHER / "patches" / PATCH_NAME).read_bytes()
        if not matches(bundle, pinned):
            parser.error("The existing 2.123 bundle does not match its pinned checksum")
        with zipfile.ZipFile(io.BytesIO(bundle)) as archive:
            source_manifest = json.loads(archive.read("manifest.json"))
        if source_manifest["source_version"] != "2.090":
            parser.error("The existing 2.123 bundle does not identify the English 2.090 disc")
        source = {item["path"]: dict(size=item["source_size"], sha256=item["source_sha256"])
                  for item in source_manifest["files"]}
    else:
        source = {}
    if source and set(source) != {item["path"] for item in target["files"]}:
        parser.error("The source and target manifests list different game files")
    output = args.resources / "patches" / patch_name
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_suffix(".part")
    try:
        entries = []
        work = [(index, item, source.get(item["path"]), args.disc, args.patched)
                for index, item in enumerate(target["files"])]
        with ProcessPoolExecutor(max_workers=args.jobs) as pool, zipfile.ZipFile(temporary, "w") as archive:
            for entry, delta in pool.map(build_entry, work):
                if delta is not None:
                    write_member(archive, entry["delta"], delta)
                entries.append(entry)
                print(entry["path"], flush=True)
            manifest = dict(format=1, source_version=args.source_version, target_version=target["version"], files=entries)
            write_member(archive, "manifest.json", json.dumps(manifest, sort_keys=True, indent=2).encode() + b"\n")
        temporary.replace(output)
        descriptor = dict(size=output.stat().st_size, sha256=hashlib.sha256(output.read_bytes()).hexdigest())
        (args.resources / descriptor_name).write_text(json.dumps(descriptor, indent=2) + "\n")
        validate_bundle(args.resources, args.source_version)
        print(f"Verified {output}: {descriptor}")
    finally:
        temporary.unlink(missing_ok=True)


if __name__ == "__main__":
    main()
