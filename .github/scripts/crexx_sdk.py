"""Install a matching GitHub snapshot SDK when it supports native forging."""
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

RUNTIME = "rxvml rxpashim rxvmplugin rxvmref rxvmmemory rxbin platform decnumber avl_tree rxpa"


def compatible(root, windows):
    bin_dir = root / "bin"
    tools = "rxc rxas rxlink rxvm rxforge" + (" crexx" if windows else "")
    required = [name + (".exe" if windows else "") for name in tools.split()]
    required.extend(["library.rxbin", "classlib.rxbin"])
    required.append("rxvm_jit_orc.dll" if windows else "librxvm_jit_orc.so")
    if not all((bin_dir / name).is_file() for name in required):
        return False
    if not (root / "include/crexx_version.h").is_file():
        return False
    for lib in (RUNTIME + " rxcstream_static rxstdlib_forge rxvm_mc_decimal_manual").split():
        names = [lib + ".a" if lib in ("rxvm_mc_decimal_manual", "rxcstream_static") else f"lib{lib}.a"]
        if windows:
            names.extend([lib + ".lib", lib + ".a", f"lib{lib}.a"])
        if not any((bin_dir / name).is_file() for name in names):
            return False
    return True


def download(url, path):
    subprocess.run(["curl", "-fsSL", "--retry", "2", "-o", str(path), url], check=True)


def install(platform, home):
    revision = Path("crexx/revision.txt").read_text().strip()
    if not re.fullmatch("[0-9a-f]{40}", revision):
        raise ValueError("Invalid cREXX revision")
    name = f"CREXX-sdk-{revision}-{platform}.zip"
    with tempfile.TemporaryDirectory() as temp:
        metadata = Path(temp, "release.json")
        archive = Path(temp, name)
        try:
            download("https://api.github.com/repos/rvjansen/CREXX/releases/tags/dev-snapshot", metadata)
            assets = json.loads(metadata.read_bytes())["assets"]
            asset = next((a for a in assets if a["name"] == name), None)
            if not asset or not asset.get("digest"):
                print(f"No published digest for {name}")
                return False
            download(f"https://github.com/rvjansen/CREXX/releases/download/dev-snapshot/{name}", archive)
        except subprocess.CalledProcessError:
            print("Snapshot unavailable")
            return False
        if asset["digest"] != "sha256:" + hashlib.sha256(archive.read_bytes()).hexdigest():
            raise ValueError(f"Checksum mismatch for {name}")
        # Preserve executable permissions on macOS.
        subprocess.run(["tar", "-xf", str(archive), "-C", temp], check=True)
        root = Path(temp, "CREXX-sdk-" + platform)
        if not compatible(root, platform.startswith("windows")):
            print(f"{name} lacks native forge dependencies")
            return False
        home.parent.mkdir(parents=True, exist_ok=True)
        shutil.move(str(root), str(home))
        shutil.copytree(home / "include", home / "generated", dirs_exist_ok=True)
        print(f"Installed verified {name}")
        return True


if __name__ == "__main__":
    if not install(sys.argv[1], Path(sys.argv[2])):
        print("Using pinned source build")
