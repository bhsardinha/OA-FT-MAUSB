"""icon.py: the Windows icon from the round drawing: the white around it is cut off and the badge fills the whole icon.
usage: python icon.py DRAWING FOLDER     (needs Pillow) writes FOLDER/panel.ico (16 to 256) and FOLDER/icon.png (176, the About page)"""
import sys
from PIL import Image, ImageChops, ImageDraw
im = Image.open(sys.argv[1]).convert('RGB'); w, h = im.size
ink = im.convert('L').point(lambda v: 255 if v < 215 else 0)                 # the rim is darker than this; the white and its JPEG noise are not
row = lambda box: ink.crop(box).getbbox()
x0, y0, x1, y1 = row((0, h // 3, w, 2 * h // 3))[0], row((w // 3, 0, 2 * w // 3, h))[1], row((0, h // 3, w, 2 * h // 3))[2], row((w // 3, 0, 2 * w // 3, h))[3]
cut = 2; x0 += cut; y0 += cut; x1 -= cut; y1 -= cut                          # inside the rim's soft edge, so no white line stays
print('badge %d..%d x %d..%d of %d x %d' % (x0, x1, y0, y1, w, h))
big = im.crop((x0, y0, x1, y1)).resize((1024, 1024), Image.LANCZOS)
m = Image.new('L', (4096, 4096), 0); ImageDraw.Draw(m).ellipse((0, 0, 4095, 4095), fill=255); big.putalpha(m.resize((1024, 1024), Image.LANCZOS))
def at(n):                                                                    # shrunk with its transparency counted in, so the edge stays clean
    r, g, b, a = big.split(); s = Image.merge('RGBA', [ImageChops.multiply(c, a) for c in (r, g, b)] + [a]).resize((n, n), Image.BOX if n < 64 else Image.LANCZOS); p = s.load()
    for y in range(n):
        for x in range(n):
            c = p[x, y]; p[x, y] = tuple(min(255, round(v * 255 / c[3])) for v in c[:3]) + (c[3],) if c[3] else (0, 0, 0, 0)
    return s
sizes = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]; pics = [at(n) for n in sizes]
pics[-1].save(sys.argv[2] + '/panel.ico', sizes=[(n, n) for n in sizes], append_images=pics[:-1]); at(176).save(sys.argv[2] + '/icon.png', optimize=True)
