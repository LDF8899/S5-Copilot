"""Build self-contained SwitchLog screen targets and verify the PNG sampling areas."""
from pathlib import Path
import colorsys, base64, csv, json, zipfile
from PIL import Image, ImageDraw, ImageFont, ImageCms

HERE = Path(__file__).resolve().parent
OUT = HERE.parents[1]/"build"/"SwitchLog-Charts"
OUT.mkdir(parents=True,exist_ok=True)
W,H = 3840,2160
profile = ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB")).tobytes()
cards,rows,files = [],[],[]
def gray(v): return (v,v,v)
def hsv(h,s,v): return tuple(round(255*x) for x in colorsys.hsv_to_rgb(h/360,s,v))
def new(i,slug,title,desc,tip,bg=24):
    global im,d,key
    key = f"{i:02d}-{slug}"
    cards.append(dict(key=key,title=title,desc=desc,tip=tip))
    im=Image.new("RGB",(W,H),gray(bg))
    d=ImageDraw.Draw(im)
    for x,y,sx,sy in [(72,72,1,1),(3768,72,-1,1),(72,2088,1,-1),(3768,2088,-1,-1)]:
        for width,value in [(48,0),(20,245)]:
            d.line([(x+sx*128,y),(x,y),(x,y+sy*128)],gray(value),width,joint="curve")
    d.ellipse((107,107,147,147),fill=gray(245),outline=gray(0),width=6)
    # Four binary ID marks in the top margin, least significant at right.
    for j in range(4):
        x=1810+60*j
        d.rectangle((x,47,x+39,86),gray(225 if i & (8>>j) else 48),outline=gray(160),width=3)
def patch(name,x,y,w,h,rgb,draw=True):
    if draw: d.rectangle((x,y,x+w-1,y+h-1),rgb)
    a,b,c,e=x+3*w//10,y+3*h//10,x+7*w//10,y+7*h//10
    rows.append([key,name,*rgb,x,y,x+w,y+h,a,b,c,e])
def grid(colors,n,m,x=192,y=180,w=3456,h=1800,g=16,prefix=""):
    assert len(colors)==n*m
    for j,v in enumerate(colors):
        col,r=j%n,j//n
        patch(f"{prefix}R{r+1:02}C{col+1:02}",x+col*w//n+g//2,y+r*h//m+g//2,w//n-g,h//m-g,v)
def save():
    path=OUT/(key+".png")
    im.save(path,icc_profile=profile)
    with Image.open(path) as test:
        assert test.size==(W,H) and test.mode=="RGB"
        for row in rows:
            if row[0]!=key: continue
            assert test.crop(tuple(row[-4:])).getextrema()==tuple((v,v) for v in row[2:5])
    cards[-1]["img"]="data:image/png;base64,"+base64.b64encode(path.read_bytes()).decode()
    cards[-1]["count"]=sum(r[0]==key for r in rows)
    files.append(path)
new(1,"LP5","格调对照","LP5 四段全程使用这张卡。固定白平衡和曝光，只切换原厂格调。","上排 16 级灰阶，中间是三档亮度的 12 色相，下排为逆序灰阶。比较同一格调重复拍摄时的波动。")
levels=[0,8,16,32,48,64,80,96,112,128,144,160,192,216,235,255]
grid(list(map(gray,levels)),16,1,h=330,g=10,prefix="T")
grid([hsv(h,.78,v) for v in (.94,.66,.38) for h in range(0,360,30)],12,3,y=510,h=1140,g=16,prefix="M")
grid(list(map(gray,levels[::-1])),16,1,y=1650,h=330,g=10,prefix="B")
save()
new(2,"Field","屏幕均匀性","先检查滚动条纹、反光、暗角和屏幕亮度漂移。","画面主体为 RGB 128。看录制回放，排除移动条纹。九个采样区没有可见边框，供比较中心和四周。",128)
for j in range(9): patch(f"U{j+1}",320+1440*(j%3),240+720*(j//3),320,240,gray(128),False)
save()
new(3,"Gray64","64 级灰阶","检查灰阶单调性、暗部合并和亮部压缩。","每行从左到右，共 8 行，输入值按 round(255 × i / 63) 排列。显示器灰阶不等同于场景曝光档位。")
grid([gray(round(255*j/63)) for j in range(64)],8,8,g=8)
save()
new(4,"Channels","RGB / CMY 通道","对比单通道与双通道输入，观察其他通道如何响应。","从上到下为红、绿、蓝、青、品红、黄。每行从 0 到 255 共 16 级。屏幕原色不能直接当作传感器基色。")
grid([tuple(int(t)*17*j for t in m) for m in ("100","010","001","011","101","110") for j in range(16)],16,6,g=10)
save()
new(5,"Chroma","色相与饱和度","观察高饱和色的色相漂移、压缩和通道剪切。","12 列色相从红色开始，每列相隔 30°。HSV 明度固定为 90%，饱和度从上到下为 0、20、40、60、80、100%。")
grid([hsv(h,s/5,.9) for s in range(6) for h in range(0,360,30)],12,6)
save()
new(6,"Levels","同色相多亮度","比较不同信号强度下的颜色变化，辅助判断曲线前后的差异。","每列保持同一 HSV 色相和 70% 饱和度，从上到下增加明度。需要配合相机曝光包围，不能只凭这张图判断 ISP 顺序。")
grid([hsv(h,.7,v/255) for v in (32,56,88,128,168,208,248) for h in range(0,360,30)],12,7,h=1792)
save()
new(7,"Limits","近黑与近白","查找暗部合并、白位截断和电平设置问题。","上两行依次为 0–31，下两行依次为 224–255。这里是屏幕输入码值，不能把 16 和 235 当成相机录制电平边界。")
grid([gray(j) for j in [*range(32),*range(224,256)]],16,4,g=6)
save()
new(8,"Holdout","混合色盲测","用于独立复核。拟合参数时保留整张卡，不把它用于训练。","自定义暖色、冷色、低饱和色和中性灰，共 24 块。用于跨次比较，不代表标准色卡或真实肤色的光谱。")
grid([tuple(bytes.fromhex(x)) for x in """714433 9b634b c28d70 dba087 e8bea3 f3d5b3
394777 516a96 4a8890 679b79 849449 b8bd79
854965 b47486 c48032 d7ac59 9581aa 70678a
242424 484848 707070 989898 c0c0c0 e8e8e8""".split()],6,4,g=22)
save()
new(9,"Ramps","连续渐变","在原片中检查色带、断层和色相跳变。","从上到下为灰、红、绿、蓝、青、品红、黄及连续色相带。前七条各有 256 级，每级宽 13 像素。此页仅作目视检查。")
for j,mask in enumerate(("111","100","010","001","011","101","110","hue")):
    for x in range(3328):
        c=hsv(360*x/3328,.9,.94) if j==7 else tuple(int(t)*(x//13) for t in mask)
        d.line((256+x,186+j*225,256+x,397+j*225),c)
save()
with (OUT/"patches.csv").open("w",encoding="utf-8-sig",newline="") as f:
    writer=csv.writer(f)
    writer.writerow("card,id,R,G,B,x0,y0,x1,y1,roi_x0,roi_y0,roi_x1,roi_y1".split(","))
    writer.writerows(rows)
html=(HERE/"viewer.html").read_text(encoding="utf8").replace("/*CARDS*/",json.dumps(cards,ensure_ascii=False))
(OUT/"SwitchLog电子色卡.html").write_text(html,encoding="utf8")
(OUT/"拍摄说明.md").write_bytes((HERE/"README.md").read_bytes())
with zipfile.ZipFile(OUT.with_suffix(".zip"),"w",zipfile.ZIP_DEFLATED) as z:
    for p in [*files,OUT/"patches.csv",OUT/"SwitchLog电子色卡.html",OUT/"拍摄说明.md"]: z.write(p,p.name)
with zipfile.ZipFile(OUT.with_suffix(".zip")) as z: assert z.testzip() is None
print(len(files),"cards",len(rows),"verified patches",OUT)
