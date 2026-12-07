"""Assembles the power-on intro frames (ccsim --intro DIR) into an animated GIF at 2x, for review.

Usage: python3 tools/design/intro_gif.py DIR OUT.gif
"""
import glob
import os
import sys

from PIL import Image


def main(src, out):
    paths = sorted(glob.glob(os.path.join(src, 'intro_*.png')))
    if not paths:
        sys.exit(f'intro_gif: no intro_*.png in {src}')
    frames = [Image.open(p).convert('RGB').resize((480, 640), Image.NEAREST) for p in paths]
    hold = [Image.new('RGB', (480, 640), (11, 13, 16))] * 10  # a pause on the Ready background before the loop restarts
    seq = frames + hold
    seq[0].save(out, save_all=True, append_images=seq[1:], duration=40, loop=0, optimize=True)
    print(f'intro_gif: {len(frames)} frames to {out}')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
