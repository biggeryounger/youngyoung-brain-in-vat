"""Run with Python 3 and Pillow in the asset folder."""
import csv
from pathlib import Path
from PIL import Image, ImageChops

root = Path(__file__).resolve().parent
with (root / 'palette.csv').open(encoding='utf8') as stream:
    colors = {tuple(bytes.fromhex(row[2][1:])) + (255,) for row in list(csv.reader(stream))[1:]}
assert len(colors) == 16
colors.add((0, 0, 0, 0))


def read(path, width=64):
    image = Image.open(root / path).convert('RGBA')
    assert image.size == (width, 64), path
    assert all(color in colors for count, color in image.getcolors(4096)), path
    return image


for icon in ('energy.png', 'mood.png', 'bubbles.png'):    assert read(icon).getbbox()
for view in ('top', 'side', 'front', 'back', 'side_sleep', 'side_withered', 'side_body'):
    assert read(f'brain_{view}.png').getbbox()
for name in 'ambient feed eeg zzz question signal connect idle sleep withered'.split():
    sheet = read(f'{name}_8f.png', 512)
    for i in range(8):
        frame = read(f'frames/{name}/{i:02}.png')
        assert frame.tobytes() == sheet.crop((64*i, 0, 64*i+64, 64)).tobytes(), (name, i)
        if name in ('zzz', 'question'):
            following = read(f'frames/{name}/{(i+1)%8:02}.png')
            assert ImageChops.offset(frame, -8, 0).tobytes() == following.tobytes(), (name, i)
assert Image.alpha_composite(read('brain_side_body.png'), read('frames/connect/07.png')).tobytes() == read('brain_side.png').tobytes()
assert not read('frames/connect/00.png').getbbox()
assert not read('frames/feed/07.png').getbbox()
print('OK: 10 stills, 80 frames, 10 sheets, palette, alpha, connection and feed endpoints')

for name in ('quota', 'quota_empty'):
    assert read(name + '.png').getbbox()
overview = Image.open(root / 'states.png')
assert overview.size == (960, 480)
for index, name in enumerate('idle thinking running waiting approval success error disconnected'.split()):
    strip = Image.open(root / 'square' / (name + '_8f.png'))
    assert strip.size == (1920, 240)
    x, y = index % 4 * 240, index // 4 * 240
    assert overview.crop((x, y, x+240, y+240)).tobytes() == strip.crop((0, 0, 240, 240)).tobytes()
    for frame in range(8):
        left = frame * 240
        assert strip.getpixel((left, 0)) == (0, 0, 0)
        assert strip.getpixel((left+192, 239)) != (0, 0, 0)
        assert bool(strip.crop((left, 0, left+240, 1)).getbbox()) == (name != 'disconnected')
print('OK: square overview, 64 display samples and two quota masks')
