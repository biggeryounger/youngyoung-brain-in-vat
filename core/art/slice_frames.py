"""Slice the confirmed 8-frame sheet (独立帧) into per-frame art PNGs.

The sheet layout is fixed: 1152×864, four cards per row with caption text below
each card and a sheet title in the top-left corner. Crop boxes avoid both, and
every frame is letterboxed onto the same 160×128 window so the animation stays
aligned.

Usage: python3 core/art/slice_frames.py [sheet.png]
"""

import sys
from pathlib import Path

from PIL import Image

ART = Path(__file__).resolve().parent
NAMES = ['idle-0', 'idle-1', 'idle-2', 'idle-3',
         'thinking-0', 'thinking-1', 'withered', 'sleep']
WIDTH, HEIGHT = 160, 128
CARD_LEFTS = (30, 310, 590, 870)     # sheet x of each card edge
CARD_TOPS = (90, 450)                # sheet y of each card row
CROP = (12, 10, 245, 262)            # per-card art window (card-relative box)
# Measured drift between the generated frames; shifting each crop window by
# its offset aligns every frame's content to idle-0 so frame swaps never jump.
FRAME_OFFSETS = {
    'idle-0': (0, 0), 'idle-1': (-1, 0), 'idle-2': (-1, 0), 'idle-3': (-2, 0),
    'thinking-0': (0, -1), 'thinking-1': (-1, -1),
    'withered': (-1, -1), 'sleep': (-2, -1),
}
FLOAT_PAD = 3                        # vertical headroom so the float never clips
FIT_HEIGHT = HEIGHT - FLOAT_PAD * 2  # art fits inside, background pads the rest


def boxes():
    left0, top0, left1, top1 = CROP
    for row, top in enumerate(CARD_TOPS):
        for col, left in enumerate(CARD_LEFTS):
            name = NAMES[row * 4 + col]
            dx, dy = FRAME_OFFSETS[name]
            yield name, (left + left0 + dx, top + top0 + dy,
                         left + left1 + dx, top + top1 + dy)


def main():
    source = Path(sys.argv[1]) if len(sys.argv) > 1 else ART / 'frames-source.jpeg'
    sheet = Image.open(source).convert('RGB')
    out = ART / 'frames'
    out.mkdir(exist_ok=True)
    for name, box in boxes():
        crop = sheet.crop(box)
        scale = min(WIDTH / crop.width, FIT_HEIGHT / crop.height)
        size = (max(1, round(crop.width * scale)), max(1, round(crop.height * scale)))
        canvas = Image.new('RGB', (WIDTH, HEIGHT), crop.getpixel((2, 2)))
        art = crop.resize(size, Image.Resampling.LANCZOS)
        canvas.paste(art, ((WIDTH - size[0]) // 2, FLOAT_PAD + (FIT_HEIGHT - size[1]) // 2))
        canvas.save(out / f'{name}.png')
        print(out / f'{name}.png', size)


if __name__ == '__main__':
    main()
