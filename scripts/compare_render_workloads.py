"""Compare retained fixed-tick workloads, scoped counters and final native captures."""
import argparse
import json
from pathlib import Path

from PIL import Image, ImageChops


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--allow-draw-reduction', action='store_true',
                        help='Allow engine batching to reduce draw counts while preserving pixels/state')
    parser.add_argument('before', type=Path)
    parser.add_argument('after', type=Path)
    args = parser.parse_args()
    before = json.loads((args.before / 'summary.json').read_text())
    after = json.loads((args.after / 'summary.json').read_text())
    results = {}
    for scenario in before:
        initial = json.loads((args.before / (scenario + '.json')).read_text())
        final = json.loads((args.after / (scenario + '.json')).read_text())
        for key in ('time', 'ticks', 'track', 'player_laps', 'completed', 'eliminated',
                    'replaying', 'loadouts', 'diagnostic_seed'):
            if initial['race'].get(key) != final['race'].get(key):
                raise AssertionError('Gameplay state changed: ' + scenario + '/' + key)
        counts_valid = (len(initial['draw_calls']) == len(final['draw_calls']) and
                        sum(final['draw_calls']) <= sum(initial['draw_calls'])) if args.allow_draw_reduction else initial['draw_calls'] == final['draw_calls']
        if not counts_valid:
            raise AssertionError('Per-frame draw counts changed: ' + scenario)
        images = [Image.open(directory / (scenario + '.png')).convert('RGB')
                  for directory in (args.before, args.after)]
        if images[0].size != images[1].size:
            raise AssertionError('Capture dimensions changed')
        difference = ImageChops.difference(*images)
        pixels = list(difference.getdata())
        changed = sum(any(pixel) for pixel in pixels)
        maximum = max(max(pixel) for pixel in pixels)
        # Tiny GPU color rounding differences are allowed; geometry shifts are not.
        if changed > 32 or maximum > 2:
            raise AssertionError(f'Capture differs: {scenario}: {changed} pixels, max {maximum}')
        result = {'changed_pixels': changed, 'maximum_channel_difference': maximum,
                  'before': before[scenario], 'after': after[scenario]}
        results[scenario] = result
        print(scenario, 'pixel/state/draw-count comparison passed;',
              'scratch allocations', before[scenario]['scratch_allocations'], '->',
              after[scenario]['scratch_allocations'])
    (args.after / 'comparison.json').write_text(json.dumps(results, indent=2))


if __name__ == '__main__':
    main()
