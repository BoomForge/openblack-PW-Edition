#!/usr/bin/env python3
"""Encode a PW take, verify all frames, then remove only its generated PNGs."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

FRAME = re.compile(r"frame-([0-9]{6})\.png")
# Showcase master: very low compression; compatible 8-bit 4:2:0 MP4.
H264_QUALITY = ["-c:v", "libx264", "-preset", "slow", "-crf", "10"]
MPEG4_QUALITY = ["-c:v", "mpeg4", "-q:v", "1"]


def encoder():
    ffmpeg = shutil.which("ffmpeg")
    ffprobe = shutil.which("ffprobe")
    if not ffmpeg or not ffprobe:
        raise RuntimeError("FFmpeg and ffprobe required. Ubuntu: sudo apt install ffmpeg")
    listing = subprocess.run([ffmpeg, "-hide_banner", "-encoders"], check=True,
                             capture_output=True, text=True, timeout=30).stdout
    names = {line.split()[1] for line in listing.splitlines()
             if len(line.split()) >= 2 and line.split()[0].startswith("V")}
    if "libx264" in names:
        return ffmpeg, ffprobe, H264_QUALITY.copy()
    if "mpeg4" in names:
        return ffmpeg, ffprobe, MPEG4_QUALITY.copy()
    raise RuntimeError("FFmpeg lacks an MP4 encoder (libx264 or mpeg4)")


def sequence(folder):
    frames = sorted((p for p in folder.iterdir() if FRAME.fullmatch(p.name)),
                    key=lambda p: p.name)
    if not frames or len(frames) > 10801:
        raise RuntimeError("Expected a PW image sequence of 1–10801 frames")
    for i, p in enumerate(frames):
        if p.name != f"frame-{i:06d}.png" or p.is_symlink() or not p.is_file():
            raise RuntimeError("Frame sequence is missing a frame or contains an unsafe path")
    return frames


def fingerprint(p):
    stat = p.stat()
    return stat.st_dev, stat.st_ino, stat.st_size, stat.st_mtime_ns


def encode(folder, fps, expected=0):
    folder = Path(folder).resolve(strict=True)
    frames = sequence(folder)
    if expected and len(frames) != expected:
        raise RuntimeError(f"Expected {expected} frames, found {len(frames)}")
    if not 24 <= fps <= 60:
        raise RuntimeError("FPS must be 24–60")
    output = folder / "video.mp4"
    partial = folder / "video.partial.mp4"
    if output.exists() or output.is_symlink() or partial.exists() or partial.is_symlink():
        raise RuntimeError("Video or partial output already exists; move it aside before retrying")
    originals = [fingerprint(p) for p in frames]
    ffmpeg, ffprobe, codec = encoder()
    try:
        subprocess.run([ffmpeg, "-nostdin", "-hide_banner", "-loglevel", "error",
                        "-xerror", "-n", "-framerate", str(fps), "-start_number", "0",
                        "-i", str(folder / "frame-%06d.png"), "-frames:v", str(len(frames)),
                        "-vf", "pad=ceil(iw/2)*2:ceil(ih/2)*2", *codec,
                        "-pix_fmt", "yuv420p", "-movflags", "+faststart", str(partial)],
                       check=True)
        probe = subprocess.run([ffprobe, "-v", "error", "-select_streams", "v:0",
                                "-count_frames", "-show_entries",
                                "stream=nb_read_frames,width,height,codec_name", "-of", "json",
                                str(partial)], check=True, capture_output=True, text=True)
        streams = json.loads(probe.stdout)["streams"]
        if (len(streams) != 1 or int(streams[0]["nb_read_frames"]) != len(frames)
                or int(streams[0]["width"]) < 2 or int(streams[0]["height"]) < 2
                or partial.stat().st_size == 0):
            raise RuntimeError("Encoded video did not contain every captured frame")
        # Decode the actual video as well, treating decoder errors as fatal.
        subprocess.run([ffmpeg, "-nostdin", "-v", "error", "-xerror", "-i", str(partial),
                        "-map", "0:v:0", "-f", "null", "-"], check=True)
        if any(p.is_symlink() or fingerprint(p) != old for p, old in zip(frames, originals)):
            raise RuntimeError("Source frames changed during encoding; no cleanup performed")
        # Atomic no-overwrite publication on the same filesystem.
        os.link(partial, output)
        partial.unlink()
    except Exception:
        if partial.is_file() and not partial.is_symlink():
            partial.unlink()
        raise
    remaining = 0
    for p, old in zip(frames, originals):
        try:
            if p.is_symlink() or fingerprint(p) != old:
                remaining += 1
                continue
            p.unlink()
        except OSError:
            remaining += 1
    print(f"Verified video: {output}; {remaining} source frames remain", flush=True)
    return remaining


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--take", type=Path)
    parser.add_argument("--fps", type=int, default=30)
    parser.add_argument("--expected", type=int, default=0)
    args = parser.parse_args()
    try:
        if args.check:
            encoder()
            return 0
        if args.take is None:
            raise RuntimeError("No capture folder supplied")
        remaining = encode(args.take, args.fps, args.expected)
        return 3 if remaining else 0
    except Exception as exc:
        print(f"PW video: {exc}. Source frames retained.", file=sys.stderr, flush=True)
        return 1


if __name__ == "__main__":
    sys.exit(main())
