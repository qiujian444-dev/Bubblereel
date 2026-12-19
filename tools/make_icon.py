from PIL import Image, ImageDraw, ImageFilter
import pathlib, math
root = pathlib.Path(__file__).resolve().parent.parent
S = 4
N = 256 * S
def lerp(a,b,t): return tuple(int(a[i]+(b[i]-a[i])*t) for i in range(3))
# gradient background
img = Image.new('RGBA',(N,N),(0,0,0,0))
top=(255,146,92); bot=(255,88,110)
grad = Image.new('RGBA',(N,N))
gp = grad.load()
for y in range(N):
    c=lerp(top,bot,y/(N-1))
    for x in range(N): gp[x,y]=(c[0],c[1],c[2],255)
mask=Image.new('L',(N,N),0)
ImageDraw.Draw(mask).rounded_rectangle((8*S,8*S,248*S,248*S), radius=58*S, fill=255)
img.paste(grad,(0,0),mask)
d=ImageDraw.Draw(img,'RGBA')
# soft highlight circle top-left
hl=Image.new('RGBA',(N,N),(0,0,0,0))
ImageDraw.Draw(hl).ellipse((20*S,20*S,220*S,200*S), fill=(255,255,255,26))
img.alpha_composite(Image.composite(hl, Image.new('RGBA',(N,N),(0,0,0,0)), mask))
d=ImageDraw.Draw(img,'RGBA')
def P(x,y): return (int(x*S),int(y*S))
# tail (behind body)
tail=[(168,128),(230,84),(224,132),(236,170),(170,146)]
d.polygon([P(x,y) for x,y in tail], fill=(255,236,214,255))
# body fat ellipse
d.ellipse((int(34*S),int(82*S),int(196*S),int(182*S)), fill=(255,246,228,255))
# belly shade
d.ellipse((int(52*S),int(132*S),int(186*S),int(182*S)), fill=(255,226,196,255))
d.ellipse((int(34*S),int(82*S),int(196*S),int(174*S)), fill=(255,246,228,255))
# top fin
d.pieslice((int(96*S),int(58*S),int(156*S),int(118*S)), 200, 340, fill=(255,196,138,255))
# side fin
d.pieslice((int(108*S),int(126*S),int(160*S),int(166*S)), 15, 160, fill=(255,206,152,255))
# eye
d.ellipse((int(72*S),int(106*S),int(100*S),int(134*S)), fill=(36,50,74,255))
d.ellipse((int(79*S),int(111*S),int(88*S),int(120*S)), fill=(255,255,255,255))
d.ellipse((int(91*S),int(124*S),int(96*S),int(129*S)), fill=(255,255,255,200))
# blush
d.ellipse((int(54*S),int(136*S),int(76*S),int(148*S)), fill=(255,150,140,150))
# mouth
d.arc((int(64*S),int(130*S),int(92*S),int(152*S)), 20, 110, fill=(36,50,74,255), width=int(3.6*S))
# bubbles
for (x,y,r) in [(208,58,7),(224,38,4),(200,36,3)]:
    d.ellipse((int((x-r)*S),int((y-r)*S),int((x+r)*S),int((y+r)*S)), outline=(255,255,255,210), width=int(2.6*S))
img = img.resize((256,256), Image.LANCZOS)
out = root/'src'/'app.ico'
img.save(out, format='ICO', sizes=[(16,16),(24,24),(32,32),(48,48),(64,64),(128,128),(256,256)])
img.save(root/'docs'/'icon-preview.png')
print('icon saved', out, out.stat().st_size)
