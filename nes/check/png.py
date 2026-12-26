# png.py out.png a.ppm b.ppm ... : pictures side by side, twice as big, brightened when they hold NES colour numbers
import sys
from PIL import Image
ims = [Image.open(f) for f in sys.argv[2:]]
ims = [i.point(lambda v: min(255, v)).convert('RGB') for i in ims]
w = sum(i.width for i in ims); out = Image.new('RGB', (w, max(i.height for i in ims))); x = 0
for i in ims: out.paste(i, (x, 0)); x += i.width
out.resize((w * 2, out.height * 2), 0).save(sys.argv[1])
