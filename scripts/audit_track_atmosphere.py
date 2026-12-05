"""Capture the twelve tracks and measure Enhanced Balanced in the Windows Release package."""
import argparse
import csv
import os
from pathlib import Path
import re
import subprocess

from PIL import Image, ImageDraw
from local_config import ROOT, game_directory, resolve_track

TIMING = re.compile(r"PIPELINE_TIMING 1 (.*?) \(1920, 1080\) median GPU ms ([\d.]+) 1% low FPS ([\d.]+)")

def report(output, tracks):
    rows = []
    panels = []
    for name in tracks:
        log = output / (name + ".log")
        if not log.exists():
            continue
        data = log.read_text(encoding="utf-8", errors="replace")
        samples = TIMING.findall(data)
        if len(samples) != 3 or "ROADWARS_GRAPHICS_PIPELINE_OK" not in data or "ERROR:" in data:
            continue
        tails = re.findall(r"PIPELINE_TAIL 1 GPU p99 ms ([\d.]+) longest frame ms ([\d.]+) vehicle (.*)", data)
        if len(tails) != len(samples):
            continue
        for i, ((gpu, ms, low), tail) in enumerate(zip(samples, tails), 1):
            rows.append((name, i, gpu, ms, low, *tail, float(low) >= 60))
        panel = Image.new("RGB", (1080, 230))
        for col, (level, label) in enumerate([(-1, "Original"), (1, "Balanced"), (2, "Cinematic")]):
            frame = Image.open(output / f"{name}_{level}_03.png")
            panel.paste(frame.resize((360, 202), Image.Resampling.LANCZOS), (360*col, 28))
            ImageDraw.Draw(panel).text((360*col+8, 7), f"{name}  /  {label}", fill="white")
        panels.append(panel)
        if name in {"Frozen Valley", "Dark Forest", "City Assault"}:
            clip = [Image.open(output / f"{name}_1_{i:02}.png").resize((960, 540), Image.Resampling.LANCZOS)
                    for i in range(12)]
            clip[0].save(output / (name + ".webp"), save_all=True, append_images=clip[1:],
                         duration=83, quality=86, loop=0)
    if panels:
        sheet = Image.new("RGB", (1080, len(panels)*230))
        for i, panel in enumerate(panels):
            sheet.paste(panel, (0, i*230))
        sheet.save(output / "track-comparison.jpg", quality=92)
    with (output / "performance.csv").open("w", newline="", encoding="utf-8") as table:
        writer = csv.writer(table)
        writer.writerow(("track", "run", "GPU", "median_gpu_ms", "one_percent_low_fps", "gpu_p99_ms", "longest_frame_ms", "vehicle_at_longest_frame", "passes_60"))
        writer.writerows(rows)
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tracks", nargs="+")
    parser.add_argument("--output", type=Path, default=ROOT / "build/atmosphere-audit")
    args = parser.parse_args()
    assets = game_directory()
    all_tracks = sorted(p.name for p in (assets / "Tracks").iterdir() if (p / "World").is_dir())
    preferred = ["Frozen Valley", "Dark Forest", "City Assault"]
    tracks = ([resolve_track(name) for name in args.tracks] if args.tracks else
              preferred + [name for name in all_tracks if name not in preferred])
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    settings = output / "user"
    settings.mkdir(exist_ok=True)
    for name in tracks:
        print("Measuring", name, flush=True)
        log = output / (name + ".log")
        command = [str(ROOT / "bin/Release/RoadWars-RE.exe"), "--log-file", str(log),
                   "--resolution", "1920x1080", "--rendering-driver", "vulkan",
                   "--script", str(ROOT / "platform/godot/project/graphics_pipeline_smoke_test.gd"),
                   "--", "--game-dir="+str(assets), "--race", "--race-track="+name, "--race-ai=5",
                   "--race-seed=31", "--no-debug-overlay", "--atmosphere-audit",
                   "--pipeline-output="+str(output/name)]
        subprocess.run(command, env={**os.environ, "APPDATA": str(settings)}, check=True, timeout=420)
        rows = report(output, all_tracks)
        current = [r for r in rows if r[0] == name]
        if len(current) != 3:
            raise RuntimeError("Incomplete race capture: " + name)
        print(name, "minimum 1% low", min(float(r[4]) for r in current), flush=True)
    return int(any(not r[-1] for r in rows if r[0] in tracks))


if __name__ == "__main__":
    raise SystemExit(main())
