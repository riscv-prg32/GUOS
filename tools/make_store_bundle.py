#!/usr/bin/env python3
"""Pack dist/prg32-os-store-VERSION.zip, ready to publish on the Cartridge Store,
and its .sha256. Run build.sh and tools/preview/make_preview.py first.

Needs a PRG32 checkout in ../PRG32 or PRG32_REPO.
"""
import hashlib
import json
import os
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, os.environ.get("PRG32_REPO", str(ROOT.parent / "PRG32")))
from prg32.store.cartridge_format import parse_cartridge, validate_metadata  # noqa: E402
from prg32.utilities.runtime_handler import validate_cartridge_contract  # noqa: E402

CARTRIDGE = "prg32-os-esp32p4.prg32"
MEDIA = {"icon": "icon.png", "splash": "screenshot.png", "preview": "preview.mp4"}


def main():
    image = (ROOT / "dist" / CARTRIDGE).read_bytes()
    if len(image) > 131072:
        raise SystemExit("the cartridge does not fit a 128 KB slot")
    parse_cartridge(image)
    validate_cartridge_contract(image, context=CARTRIDGE)
    manifest = json.loads((ROOT / "metadata.json").read_text())
    manifest.pop("runtime", None)               # the Store derives it from the architectures
    manifest["colophon"] = json.loads((ROOT / "colophon.json").read_text())
    if manifest["colophon"]["version"] != manifest["version"]:
        raise SystemExit("metadata.json and colophon.json name different versions")
    manifest["assets"] = MEDIA
    # "esp32c6" is the SDK's name for the format that both boards load.
    manifest["architectures"] = [{"id": "esp32c6", "file": CARTRIDGE}]
    validate_metadata(manifest)
    media = {name: (ROOT / "assets" / name).read_bytes() for name in MEDIA.values()}
    if b"ftyp" not in media["preview.mp4"][:64]:
        raise SystemExit("assets/preview.mp4 is not an MP4 video")
    files = {"manifest.json": (json.dumps(manifest, indent=2, ensure_ascii=False) + "\n").encode(), **media, CARTRIDGE: image}
    out = ROOT / "dist" / f"prg32-os-store-{manifest['version']}.zip"
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as archive:
        for name, data in files.items():
            entry = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))   # the same input, the same archive
            entry.external_attr = 0o100644 << 16
            entry.compress_type = zipfile.ZIP_DEFLATED
            archive.writestr(entry, data)
    digest = hashlib.sha256(out.read_bytes()).hexdigest()
    out.with_name(out.name + ".sha256").write_text(f"{digest}  {out.name}\n")
    print(out.relative_to(ROOT), out.stat().st_size, "bytes, sha256", digest)


if __name__ == "__main__":
    main()
