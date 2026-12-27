"""Export square display references and quota masks from the shared renderer."""
import csv
import sys
import tempfile
from pathlib import Path

from PIL import Image

root = Path(__file__).resolve().parent
sys.path.insert(0, str(root.parents[1] / 'desktop'))
from companion import Brain, Core

with (root / 'palette.csv').open() as stream:
    cyan = bytes.fromhex(list(csv.reader(stream))[13][2][1:])


def render(core, state, now, opacity=0, dry=False):
    brain = Brain(7, 0, 0 if dry else 82, 64)
    brain.hour = 13
    brain.sleeping = dry
    brain.quota_opacity = opacity
    core.lib.brain_set_state(brain, state, 0)
    raw = core.frame(brain, now, square=True)
    return Image.frombytes('RGB', (120, 120), bytes(raw), 'raw', 'BGR;16')


def export(core):
    grid = Image.new('RGB', (960, 480))
    for state, name in enumerate(core.names):
        strip = Image.new('RGB', (1920, 240))
        for index in range(8):
            frame = render(core, state, 2080 + index * 260)
            square = frame.resize((240, 240), Image.Resampling.NEAREST)
            strip.paste(square, (240 * index, 0))
            if index == 0:
                grid.paste(square, (240 * (state % 4), 240 * (state // 4)))
        strip.save(root / 'square' / f'{name}_8f.png')
    grid.save(root / 'states.png')

    # 120 logical pixels fit a 60px sprite at half scale, with 2px padding.
    for dry, name in [(False, 'quota'), (True, 'quota_empty')]:
        full = render(core, 0, 2080, 255, dry)
        mask = Image.new('RGBA', (64, 64))
        for y in range(60):
            for x in range(60):
                if full.getpixel((2*x, 2*y))[1] == 255:
                    mask.putpixel((x+2, y+2), (*cyan, 255))
        mask.save(root / f'{name}.png')


if __name__ == '__main__':
    (root / 'square').mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as directory:
        export(Core(directory))
