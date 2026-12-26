"""Build the confirmed per-state frames into C pixel indices.

Usage: python3 core/art/build_frames.py   (run core/art/slice_frames.py first)
"""

from pathlib import Path

from PIL import Image

ART = Path(__file__).resolve().parent
WIDTH, HEIGHT = 160, 128
NAMES = ['idle-0', 'idle-1', 'idle-2', 'idle-3',
         'thinking-0', 'thinking-1', 'withered', 'sleep']
# Cables detach upward on disconnect: everything outside the brain body that is
# grey-blue belongs to the two lead tubes; the brain, plugs, thin wire crossing
# the fold and the nutrient line stay put.
BRAIN_BODY = (66, 82, 41, 46)        # cx, cy, rx, ry of brain + plugs silhouette
PLUG_BOXES = ((16, 68, 42, 92), (76, 46, 102, 74))
NUTRIENT_ZONE = (104, 55)            # right/below this line the nutrient line stays
DETACH_SHIFT = 96                    # px a cable travels when fully disconnected


def load_state_frames():
    frames = []
    for name in NAMES:
        path = ART / 'frames' / f'{name}.png'
        if not path.exists():
            raise SystemExit(f'missing {path}; run core/art/slice_frames.py first')
        frames.append((name, Image.open(path).convert('RGB')))
    return frames


def emit_state_frames(frames):
    """All state frames share one palette; each also gets a cable-detached pair."""
    resized = [(name, image.resize((WIDTH, HEIGHT), Image.Resampling.LANCZOS))
               for name, image in frames]
    combined = Image.new('RGB', (WIDTH, HEIGHT * len(resized)))
    for row, (_, image) in enumerate(resized):
        combined.paste(image, (0, row * HEIGHT))
    indexed = combined.quantize(colors=128, dither=Image.Dither.NONE)
    source = indexed.getpalette()
    # Index 0 stays reserved for transparency; baked frames occupy indices 1..128.
    colors = [0x0000]
    for red, green, blue in zip(source[0::3], source[1::3], source[2::3]):
        value = (red >> 3) << 11 | (green >> 2) << 5 | blue >> 3
        colors.append(0xf81e if value == 0xf81f else value)
    palette = ', '.join(f'0x{color:04x}' for color in colors)
    lines = [f'#define FRAME_COUNT {len(resized)}',
             f'#define DETACH_SHIFT {DETACH_SHIFT}',
             f'static const uint16_t frames_palette[] = {{{palette}}};']
    for name, image in resized:
        quantized = image.quantize(palette=indexed, dither=Image.Dither.NONE)
        clean, cables = detach_cables(list(quantized.getdata()), source)
        safe = name.replace('-', '_')
        lines += ['', f'static const uint8_t frame_{safe}_clean_pixels[] = {{',
                  index_rows(value + 1 for value in clean), '};']
        lines += ['', f'static const uint8_t frame_{safe}_cable_pixels[] = {{',
                  index_rows(value + 1 if value else 0 for value in cables), '};']
    return '\n'.join(lines)


def index_rows(values):
    data = list(values)
    return '\n'.join(
        f'    {", ".join(map(str, data[start:start + 32]))},'
        for start in range(0, WIDTH * HEIGHT, 32))


def detach_cables(data, source):
    """Split one frame into (clean indices, cable-only indices).

    A pixel belongs to the detachable leads when it is clearly not the frame
    background, sits outside the brain body and the implanted plugs, and is in
    the cold grey-blue family (blue at least as strong as red). A second pass
    keeps dark rims that hug already-extracted pixels, so the layer is whole.
    """
    clean, cables = list(data), [0] * (WIDTH * HEIGHT)
    border = [data[x] for x in range(WIDTH)] + [data[(HEIGHT - 1) * WIDTH + x]
                                                for x in range(WIDTH)]
    background = max(set(border), key=border.count)
    bg_red, bg_green, bg_blue = source[background * 3:background * 3 + 3]
    cx, cy, rx, ry = BRAIN_BODY

    def protected(x, y):
        if (x - cx) ** 2 * ry * ry + (y - cy) ** 2 * rx * rx <= rx * rx * ry * ry:
            return True                       # brain silhouette and thin wire stay
        if x >= NUTRIENT_ZONE[0] and y >= NUTRIENT_ZONE[1]:
            return True                       # nutrient line stays
        return any(x0 <= x < x1 and y0 <= y < y1 for x0, y0, x1, y1 in PLUG_BOXES)

    def cold(x, y):
        index = data[y * WIDTH + x]
        red, green, blue = source[index * 3:index * 3 + 3]
        return blue >= red and abs(red - bg_red) + abs(green - bg_green) \
            + abs(blue - bg_blue) >= 26

    for y in range(HEIGHT):
        for x in range(WIDTH):
            index = data[y * WIDTH + x]
            if index and index != background and not protected(x, y):
                red, green, blue = source[index * 3:index * 3 + 3]
                if blue >= red and abs(red - bg_red) + abs(green - bg_green) \
                        + abs(blue - bg_blue) >= 26:
                    cables[y * WIDTH + x] = index
    for y in range(HEIGHT):
        for x in range(WIDTH):
            if cables[y * WIDTH + x] or protected(x, y):
                continue
            index = data[y * WIDTH + x]
            if not index or index == background:
                continue
            red, green, blue = source[index * 3:index * 3 + 3]
            if blue < red or (red + green + blue) / 3 >= 55:
                continue                      # only dark rims hug their cable body
            neighbours = ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1),
                         (x - 1, y - 1), (x + 1, y - 1), (x - 1, y + 1), (x + 1, y + 1))
            if any(0 <= nx < WIDTH and 0 <= ny < HEIGHT and cables[ny * WIDTH + nx]
                   for nx, ny in neighbours):
                cables[y * WIDTH + x] = index
    for i, index in enumerate(cables):
        clean[i] = background if index else data[i]
    return clean, cables


def main():
    frames = load_state_frames()
    header = '// Generated by art/build_frames.py from the confirmed state sheet.\n\n'
    (ART.parent / 'brain_frames.h').write_text(header + emit_state_frames(frames) + '\n')


if __name__ == '__main__':
    main()

