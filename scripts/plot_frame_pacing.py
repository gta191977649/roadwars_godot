"""Plot real Godot draw-completion intervals from one or more live race captures."""
import argparse
import bisect
import csv
import json
import math
import statistics
from pathlib import Path

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt


def percentile(values, percent):
    return sorted(values)[math.ceil(len(values) * percent / 100) - 1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('captures', type=Path, nargs='+')
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--warmup', type=float, default=5)
    args = parser.parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    figure, axes = plt.subplots(len(args.captures), 2, squeeze=False,
                                figsize=(13, 2.8 * len(args.captures) + 1))
    summary = []
    with args.output.with_suffix('.csv').open('w', newline='') as stream:
        writer = csv.writer(stream)
        writer.writerow(['capture', 'elapsed_s', 'interval_ms', 'instantaneous_fps'])
        for path, (fps_ax, time_ax) in zip(args.captures, axes):
            data = json.loads(path.read_text())
            times = [(t - data['capture_start_us']) / 1e6 for t in data['draw_us']]
            intervals = [1000 * (b - a) for a, b in zip(times, times[1:])]
            steady = [dt for start, dt in zip(times, intervals) if start >= args.warmup]
            if not steady or min(intervals) <= 0:
                parser.error(f'{path}: insufficient monotonic draw samples')
            label = path.stem.removeprefix('frame_profile_')
            timing = data['timing']
            target = timing['fps_limit'] or timing['refresh_hz']
            average = 1000 / statistics.mean(steady)
            p99 = percentile(steady, 99)
            raw = [1000 / dt for dt in intervals]
            writer.writerows((label, round(t, 6), round(dt, 3), round(fps, 3))
                             for t, dt, fps in zip(times[1:], intervals, raw))
            rolling_t, rolling_fps = [], []
            for i, t in enumerate(times):
                if t - times[0] >= 1:
                    j = bisect.bisect_left(times, t - 1)
                    if i > j:
                        rolling_t.append(t)
                        rolling_fps.append((i - j) / (t - times[j]))
            fps_ax.plot(times[1:], raw, color='#61a5c2', lw=.55, label='Per-frame FPS')
            fps_ax.plot(rolling_t, rolling_fps, color='#12395c', lw=1.4, label='Trailing 1 second')
            time_ax.plot(times[1:], intervals, color='#bd6744', lw=.65)
            if target > 0:
                time_ax.axhline(1000 / target, color='#4b5968', ls='--', lw=.8)
            for ax in (fps_ax, time_ax):
                ax.axvspan(0, args.warmup, color='#dbe0e6', alpha=.4)
                ax.set_xlim(0, times[-1])
                ax.grid(axis='y', alpha=.25)
                ax.spines[['top', 'right']].set_visible(False)
                ax.set_xlabel('Seconds since race initialization')
            fps_ax.set_ylim(bottom=0)
            fps_ax.set_ylabel('FPS')
            time_ax.set_ylabel('Frame interval (ms)')
            fps_ax.set_title(label.replace('_', ' '), loc='left')
            time_ax.set_title(f'Steady state   mean {average:.1f} FPS   |   P99 {p99:.2f} ms')
            summary.append(dict(capture=label, fps_limit=timing['fps_limit'],
                                refresh_hz=timing['refresh_hz'], viewport=timing['viewport'],
                                vsync_mode=timing['vsync_mode'], initialization_ms=data['load_us']/1000,
                                warmup_s=args.warmup, frames=len(steady), mean_fps=average,
                                median_ms=statistics.median(steady), p99_ms=p99, max_ms=max(steady),
                                above_25_ms=sum(dt > 25 for dt in steady),
                                above_33_33_ms=sum(dt > 1000/30 for dt in steady)))
    axes[0, 0].legend(loc='upper right', fontsize=8)
    figure.suptitle('Road Wars   |   Live race frame pacing', fontsize=17)
    figure.tight_layout()
    figure.savefig(args.output, dpi=155)
    args.output.with_suffix('.json').write_text(json.dumps(summary, indent=2))
    print(json.dumps(summary, indent=2))


if __name__ == '__main__':
    main()
