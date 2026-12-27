"""Replay the shared renderer offline. Run with Python 3 and Pillow."""
import tempfile
from pathlib import Path

from PIL import Image
from companion import Brain, Core


def render(core, brain, time):
    raw = core.frame(brain, time)
    image = Image.new('RGB', (160, 128))
    image.putdata([(37, 35, 45) if v == 0xf81f else
                   ((v >> 11) * 8, ((v >> 5) & 63) * 4, (v & 31) * 8)
                   for v in memoryview(raw).cast('H')])
    return image


def check(core):
    brain = Brain(7, 0, 82, 64)
    brain.hour = 12
    grid = Image.new('RGB', (640, 384))
    for i in range(12):
        now = i * 1000
        core.lib.brain_set_state(brain, i if i < 8 else 0, now)
        brain.sleeping = i == 8
        if i == 9:
            core.lib.brain_feed(brain, now + 330)
        if i == 10:
            brain.vitality = brain.mood = -1
        if i == 11:
            brain.reduced_motion = 1
        image = render(core, brain, now + 800)
        grid.paste(image, (i % 4 * 160, i // 4 * 128))
        if i == 7:
            assert len(image.crop((106, 44, 154, 46)).getcolors()) == 1
        if i == 11:
            assert image == render(core, brain, now + 1600)
    expected = Path(__file__).resolve().parents[1] / 'doc/vat-runtime.png'
    with Image.open(expected) as reference:
        assert grid.resize(reference.size, Image.Resampling.NEAREST).tobytes() == reference.tobytes()
    print('OK: 12 RGB565 scenes match the approved asset integration snapshot')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as directory:
        check(Core(directory))
