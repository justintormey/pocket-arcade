"""python3 sheet.py out.png a.png b.png ...   side by side, two per row"""
import sys
from PIL import Image
ims=[Image.open(p).convert("RGB") for p in sys.argv[2:]]
w,h=ims[0].size; o=Image.new("RGB",(w*2,h*((len(ims)+1)//2)))
for i,m in enumerate(ims): o.paste(m,(i%2*w,i//2*h))
o.save(sys.argv[1])
