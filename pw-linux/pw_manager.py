#!/usr/bin/env python3
"""User-local PW Editor installer, launcher and preview-channel updater."""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request

REPO = "BoomForge/openblack-PW-Edition"
ROOT = Path.home() / ".local/share/bw-pw/editor"
RELEASES = ROOT / "versions"
CURRENT = ROOT / "current"
PREVIOUS = ROOT / "previous"
DEFAULT_GAME = ROOT.parent / "wine/drive_c/Program Files (x86)/Lionhead Studios Ltd/Black & White"
ASSET = "BW-PW-linux-x86_64.tar.gz"
MAX_ARCHIVE = 128 * 1024 * 1024
TAG = re.compile(r"pw-editor-preview-([0-9]+)")
SHA = re.compile(r"[0-9a-f]{40}")

def atomic_text(path, content, mode=0o644):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False, mode="w", encoding="utf-8") as out:
        tmp = Path(out.name)
        out.write(content)
    try:
        tmp.chmod(mode)
        os.replace(tmp, path)
    finally:
        tmp.unlink(missing_ok=True)

def link(path, target):
    tmp = path.with_name(path.name + ".new")
    tmp.unlink(missing_ok=True)
    tmp.symlink_to(target)
    os.replace(tmp, path)

def info(folder):
    obj = json.loads((folder / "build-info.json").read_text())
    if type(obj["build"]) is not int or obj["build"] <= 0 or not SHA.fullmatch(obj["commit"]):
        raise ValueError("Invalid build identity")
    return obj

def valid_game(game):
    return all((game / item).is_dir() for item in ("Data", "Scripts", "Audio"))

def game_path(explicit="", source=None):
    choices = [Path(explicit).expanduser()] if explicit else []
    if not explicit:
        for folder in (ROOT, source):
            if folder is not None and (folder / "game-path.txt").is_file():
                choices.append(Path((folder / "game-path.txt").read_text().strip()).expanduser())
        choices.append(DEFAULT_GAME)
    for candidate in choices:
        if valid_game(candidate):
            return candidate.resolve()
    raise RuntimeError("Original game folder not found. Pass the installed folder as the second argument.")

def copy_missing(source, dest):
    if not source.is_dir() or source.resolve() == dest.resolve():
        return
    for file in source.rglob("*"):
        if file.is_file() and not file.is_symlink():
            target = dest / file.relative_to(source)
            if not target.exists():
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(file, target)

def register():
    exe = Path.home() / ".local/bin/bw-pw-editor"
    atomic_text(exe, '#!/bin/bash\nset -e\nexec python3 "$HOME/.local/share/bw-pw/editor/current/pw_manager.py" launch "$@"\n', 0o755)
    icon = Path.home() / ".local/share/icons/hicolor/scalable/apps/bw-pw-editor.svg"
    atomic_text(icon, '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 128 128"><rect x="4" y="4" width="120" height="120" rx="24" fill="#16161b" stroke="#888" stroke-width="4"/><path d="M64 12H100Q116 12 116 28V100Q116 116 100 116H64Z" fill="#f4f2e9"/><text x="36" y="80" text-anchor="middle" font-family="sans-serif" font-weight="bold" font-size="43" fill="#f4f2e9">P</text><text x="89" y="80" text-anchor="middle" font-family="sans-serif" font-weight="bold" font-size="43" fill="#16161b">W</text><path d="M24 96H104" stroke="#8868cc" stroke-width="5" stroke-linecap="round"/></svg>\n')
    desktop = Path.home() / ".local/share/applications/bw-pw-editor.desktop"
    escaped = str(exe).replace("\\", "\\\\").replace('"', '\\"').replace("$", "\\$").replace(chr(96), "\\" + chr(96)).replace("%", "%%")
    atomic_text(desktop, '[Desktop Entry]\nType=Application\nName=Black & White - PW Editor\nComment=Pixelwolf OpenBlack editor preview\nExec="' + escaped + '"\nIcon=bw-pw-editor\nKeywords=Black;White;Pixelwolf;PW;OpenBlack;Editor;\nTerminal=false\nCategories=Game;Development;\nStartupNotify=true\n')

def check_runtime(source):
    engine = source / "runtime/bin/openblack"
    if not engine.is_file() or not os.access(engine, os.X_OK):
        raise RuntimeError("Engine executable missing")
    subprocess.run([str(engine), "--help"], cwd=engine.parent, check=True, stdout=subprocess.DEVNULL, timeout=30)
    if not (source / "pw_manager.py").is_file():
        raise RuntimeError("Incomplete editor package")

def install(source, explicit=""):
    source = source.resolve()
    meta = info(source)
    game = game_path(explicit, source)
    ROOT.mkdir(parents=True, exist_ok=True)
    RELEASES.mkdir(exist_ok=True)
    target = RELEASES / (str(meta["build"]) + "-" + meta["commit"][:12])
    for name in ("logs", "texture-overrides/meshes", "texture-overrides/terrain"):
        (ROOT / name).mkdir(parents=True, exist_ok=True)
    if not target.exists():
        with tempfile.TemporaryDirectory(dir=RELEASES) as temp:
            staged = Path(temp) / "payload"
            shutil.copytree(source, staged, symlinks=True, ignore=shutil.ignore_patterns("game-path.txt", "logs", "texture-overrides"))
            check_runtime(staged)
            os.replace(staged, target)
    else:
        if info(target) != meta:
            raise RuntimeError("Installed version identity mismatch")
        check_runtime(target)
    copy_missing(source / "texture-overrides", ROOT / "texture-overrides")
    atomic_text(ROOT / "game-path.txt", str(game) + "\n")
    if CURRENT.is_symlink() and CURRENT.resolve() != target:
        link(PREVIOUS, CURRENT.resolve())
    register()
    link(CURRENT, target)
    print("Installed PW Editor preview", meta["build"], meta["commit"][:12], flush=True)

def fetch(url, limit):
    request = urllib.request.Request(url, headers={"User-Agent": "PW-Editor-Updater/1", "Accept": "application/json" if "api.github.com" in url else "*/*"})
    with urllib.request.urlopen(request, timeout=60) as response:
        if not response.geturl().startswith("https://"):
            raise RuntimeError("Refusing non-HTTPS download")
        body = response.read(limit + 1)
    if len(body) > limit:
        raise RuntimeError("Download exceeds size limit")
    return body

def select_release(releases, installed):
    candidates = []
    for release in releases:
        match = TAG.fullmatch(release.get("tag_name", ""))
        if match and release.get("prerelease") and not release.get("draft") and int(match[1]) > installed:
            names = {a.get("name") for a in release.get("assets", [])}
            if {ASSET, "SHA256SUMS"}.issubset(names):
                candidates.append((int(match[1]), release["tag_name"]))
    return max(candidates, default=None)

def safe_unpack(archive, destination):
    with tarfile.open(archive, "r:gz") as tar:
        members = tar.getmembers()
        if len(members) > 20000 or sum(m.size for m in members) > 512 * 1024 * 1024:
            raise RuntimeError("Unexpected package size")
        for member in members:
            path = Path(member.name)
            if path.is_absolute() or not path.parts or path.parts[0] != "BW-PW" or ".." in path.parts:
                raise RuntimeError("Unexpected archive path")
            if member.isdev() or member.isfifo():
                raise RuntimeError("Unsupported archive member")
        tar.extractall(destination, members=members, filter="data")

def update():
    installed = info(CURRENT)["build"]
    releases = json.loads(fetch("https://api.github.com/repos/" + REPO + "/releases?per_page=30", 4 * 1024 * 1024))
    candidate = select_release(releases, installed)
    if candidate is None:
        return "You already have the latest available PW Editor preview."
    build, tag = candidate
    base = "https://github.com/" + REPO + "/releases/download/" + tag + "/"
    checksum = fetch(base + "SHA256SUMS", 4096).decode("ascii").splitlines()
    expected = next((line.split()[0] for line in checksum if len(line.split()) == 2 and line.split()[1].lstrip("*") == ASSET), "")
    if not re.fullmatch(r"[0-9a-f]{64}", expected):
        raise RuntimeError("Missing package SHA-256")
    data = fetch(base + ASSET, MAX_ARCHIVE)
    if hashlib.sha256(data).hexdigest() != expected:
        raise RuntimeError("Update checksum mismatch")
    with tempfile.TemporaryDirectory(dir=ROOT) as temp:
        folder = Path(temp)
        archive = folder / ASSET
        archive.write_bytes(data)
        safe_unpack(archive, folder)
        source = folder / "BW-PW"
        if info(source)["build"] != build:
            raise RuntimeError("Release and package version mismatch")
        install(source)
    return "Updated PW Editor to preview " + str(build)

def rollback():
    if not PREVIOUS.is_symlink():
        return "No previous managed build is available."
    target = PREVIOUS.resolve()
    if target.parent != RELEASES.resolve():
        raise RuntimeError("Invalid previous build path")
    info(target)
    check_runtime(target)
    old = CURRENT.resolve()
    link(CURRENT, target)
    link(PREVIOUS, old)
    return "Restored preview " + str(info(target)["build"])

def notify(message, error=False):
    print(message, flush=True)
    (ROOT / "logs").mkdir(parents=True, exist_ok=True)
    with (ROOT / "logs/updater.log").open("a") as log:
        log.write(message + "\n")
    if shutil.which("notify-send"):
        subprocess.run(["notify-send", "PW Editor", message], check=False)
    elif shutil.which("zenity") and os.environ.get("DISPLAY"):
        subprocess.run(["zenity", "--error" if error else "--info", "--text", message], check=False)

def launch(args):
    if args == ["--version"]:
        print(info(CURRENT))
        return 0
    if args == ["--update"]:
        notify(update())
        return 0
    if args == ["--rollback"]:
        notify(rollback())
        return 0
    while True:
        version = CURRENT.resolve()
        meta = info(version)
        with tempfile.TemporaryDirectory(dir=ROOT) as temp:
            request = Path(temp) / "request"
            env = dict(os.environ, PW_STATE_ROOT=str(ROOT), PW_UPDATE_REQUEST=str(request),
                       PW_BUILD_LABEL=str(meta["build"]) + " / " + meta["commit"][:12])
            env.setdefault("PW_CAMERA_CONTROLS", "1")
            code = subprocess.run(["bash", str(version / "play.sh"), *args], env=env).returncode
            action = request.read_text().strip() if request.is_file() else ""
        if code or action not in ("update", "rollback"):
            return code
        try:
            notify(update() if action == "update" else rollback())
        except Exception as exc:
            notify("Update not applied: " + str(exc), True)
        args = []

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("command", choices=["install", "launch", "update", "rollback", "version"])
    parser.add_argument("args", nargs=argparse.REMAINDER)
    opts = parser.parse_args()
    ROOT.mkdir(parents=True, exist_ok=True)
    with (ROOT / "manager.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        if opts.command == "install":
            install(Path(opts.args[0]), opts.args[1] if len(opts.args) > 1 else "")
        elif opts.command == "launch":
            return launch(opts.args)
        elif opts.command == "update":
            notify(update())
        elif opts.command == "rollback":
            notify(rollback())
        else:
            print(info(CURRENT))
    return 0

if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as exc:
        print("PW Editor:", exc, file=sys.stderr)
        sys.exit(1)
