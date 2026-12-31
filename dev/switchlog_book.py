"""Generate a self-contained reading edition from compare_switchlog.py outputs."""
from pathlib import Path
import base64,html,math
from compare_switchlog import OUT,data,ev,np
dest=OUT.parent/'SwitchLog-离线版'
dest.mkdir(exist_ok=True)
notes=[
'中灰与原厂公式相差不到 0.05 码。观察 −4 至 −3 EV 区间，G48 的跨度略小。它适合作为后续实拍的第一条对照曲线。',
'中灰约 285 码。在同一段 S5 输入范围内，曲线最高约 696 码。剩余空间反映这条公式的映射方式，不能换算成相机还能多拍多少档。',
'中灰几乎重合，较大的差异集中在 −5 EV 附近。验证时给暗部多留几档灰阶，避免只测一块 18% 灰卡就判定全段准确。',
'中灰偏低约 21 码。先按 k = 0.82 计算参考曲线，差距就缩小到不足 2 码。使用已含缩放补偿的 SwitchLog 输入 LUT 时，不要再手动补一次。',
'当前网格顶端的未缩放公式超过 1023。引入缩放后，高光保留了码值余量。扣除缩放后的拟合误差虽小，中灰仍与未缩放公式有明显差距。',
'中灰偏低约 15 码。在高光区间，插件与原厂公式每档分到的码值很接近，说明两条曲线高度有差距时，局部斜率仍可能相同。',
'缩放约 −0.09 EV，中灰下移约 6.6 码。检查 −4 EV 左右的残差，再看亮部几乎平行的两条线。此处只讨论 D-Log，不适用于 D-Log M。',
'这是松下原厂 G48 表的对照组。实表与解析公式也有差距，可用它了解分段插值的误差量级。不能由此判定哪台相机成像质量更好。']
def peak(r):
    v=np.array(r['a'])-r['c'];i=np.argmax(abs(v));return abs(v[i]),ev[i]
def table(head,rows):
    def tr(v,t):return '<tr>'+''.join(f'<{t}>{x}</{t}>' for x in v)+'</tr>'
    return '<div class="wrap"><table>'+tr(head,'th')+''.join(tr(v,'td') for v in rows)+'</table></div>'
def plot(r,diff=False):
    lo,hi=(-26,6) if diff else (0,1050)
    X=lambda x:50+627*(x+10)/(ev[-1]+10)
    Y=lambda y:12+164*(hi-y)/(hi-lo)
    s='<svg viewBox="0 0 695 206" xmlns="http://www.w3.org/2000/svg" font-size="12" fill="#516878">'
    for v in ([-25,-20,-15,-10,-5,0,5] if diff else [0,256,512,768,1023]):
        color='#8d9da5' if v==0 else '#dbe4e8'
        s+=f'<path d="M50 {Y(v)}H677" stroke="{color}"/><text x="42" y="{Y(v)+4}" text-anchor="end">{v}</text>'
    for x in range(-10,7,2):
        s+=f'<path d="M{X(x)} 12V176" stroke="#dbe4e8"/><text text-anchor="middle" x="{X(x)}" y="195">{x}</text>'
    a,b,c=[np.array(r[k]) for k in 'abc']
    for j,v in enumerate([a-b,a-c] if diff else [a,b]):
        col=['#d85212','#006884'][j]
        pts=' '.join(f'{X(x):.2f},{Y(y):.2f}' for x,y in zip(ev,v))
        dash='7 5' if j else 'none'
        s+=f'<polyline points="{pts}" fill="none" stroke="{col}" stroke-width="2.4" stroke-dasharray="{dash}"/>'
    return s+'</svg>'
def image(name):
    return '<img alt="曲线对比图" src="data:image/png;base64,'+base64.b64encode((OUT/name).read_bytes()).decode()+'">'
pages=[]
def page(title,body):
    n=len(pages)+1
    pages.append(f'<article id="p{n}"><div class="bar"><b>SWITCHLOG　 /　 DC-S5</b><span>G48　 ·　 4.1.0　　 {n:02} / 12</span></div><h1>{title}</h1>{body}<div class="foot">SwitchLog　 /　 曲线研究手册　　　　10-bit 全范围　·　18% 中灰 = 0 EV　·　模型数据</div></article>')
summary=table(['曲线','表中灰','公式中灰','差值','k','峰值残差'],[[f'<a href="#p{i+4}">{r["name"]}</a>',f'{r["aa"][1]:.2f}',f'{r["bb"][1]:.2f}',f'{r["aa"][1]-r["bb"][1]:+.2f}',f'{r["k"]:.2f}',f'{peak(r)[0]:.2f}'] for i,r in enumerate(data)])
page('七条 Log 曲线，怎样分配亮度？','''<p class="lead">把 SwitchLog 的视频曲线表和各品牌公开公式放在相同曝光下比较。第八行是松下原厂 V-Log，用来判断分段插值本身会带来多大偏差。</p>
<h2>先看中灰，再看整条曲线</h2>'''+summary+'''
<p>读表时先看“差值”，它表示拍摄输入相同时中灰的位置差。再看“峰值残差”，它表示扣除输入缩放后，在整段采样中找到的最大绝对误差。两列回答不同的问题。</p>
<div class="call">S-Log3 的中灰相差约 21 码，扣除输入缩放后全段最大残差约 1.69 码。Log3G10 的中灰相差约 0.05 码，暗部残差却达到约 4 码。</div>
<h2>阅读顺序</h2><p><a href="#p2">02　七组曲线叠图</a>　 ·　 <a href="#p3">03　每档码值分配</a>　 ·　 <a href="#p4">04–11　各曲线详解</a>　 ·　 <a href="#p12">12　计算与实拍核对</a></p>
<p>适用范围为一代 DC-S5 的视频 G48 表。数字来自项目曲线和解析公式，尚未用七条曲线的机内原片逐项验收。它们不能证明相机的动态范围、噪声或色域表现。</p>''')
page('同一曝光下的曲线与偏差',image('01-compare.png')+'<p>左侧看位置，右侧看偏差。横轴每向右移动一格刻度增加两档曝光。橙色差值若持续低于零，说明插件输出较低。绿色接近零时，差距主要由输入缩放解释。</p>')
page('每一档曝光跨过多少码值？',image('02-stops.png')+'''<h2>横向读一条曲线</h2><p>从 −8 EV 一直读到 +6 EV，观察暗部到高光的变化。Canon C-Log3 从 −4 至 −3 EV 跨约 21 码，从 +5 至 +6 EV 跨约 112 码。相同的一档曝光，在不同区域占用的编码空间差别很大。</p>
<h2>纵向比较同一档</h2><p>每组上行是 G48，下行是公式。比较同一列就能看到局部斜率差异。数值是两个端点之差，四舍五入后显示。码值跨度越大，理论量化越细，实际细节还受噪声与压缩影响。</p>''')
for i,r in enumerate(data):
    m,e=peak(r);a,b=r['aa'],r['bb']
    t=table(['输入','黑位','18% 灰','90% 白','网格顶端'],[['G48',*[f'{x:.2f}' for x in a]],['原厂公式',*[f'{x:.2f}' for x in b]],['差值',*[f'{x-y:+.2f}' for x,y in zip(a,b)]]])
    page(r['name'],f'''<div class="info">输入比例 k = {r["k"]:.2f}　 ·　 {math.log2(r["k"]):+.2f} EV　 ·　 表指纹 {r["tag"]}</div>
<h2>输出码值　<span>橙实线为 G48，蓝虚线为原厂公式</span></h2>{plot(r)}
<h2>差值放大　<span>橙实线为总差值，蓝虚线为扣除缩放后的残差</span></h2>{plot(r,True)}
<div class="info">横轴为相对中灰的 EV。采样峰值残差 {m:.2f} 码，出现在 {e:+.2f} EV 附近。</div>{t}<p>{notes[i]}</p>''')
page('计算方法与实拍核对','''<h2>01　先统一输入</h2><p>把场景线性输入记作 L，18% 灰取 L = 0.18。相对中灰的曝光为 E 时，L = 0.18 × 2^E。这里的 90% 白取 L = 0.9。黑位取 L = 0，不等于图上最左侧的 −10 EV。</p>
<h2>02　分开看三条曲线</h2><p>G48 用插件 C 表的 48 段增量和原厂节点宽度做分段线性插值。原厂公式为 1023 × f(L)。缩放后的目标为 1023 × f(kL)。k 是编码曲线的线性输入比例，不代表 ISO 或感光能力变化。</p>
<div class="call">总差值 = G48(L) − 1023 × f(L)<br>拟合残差 = G48(L) − 1023 × f(kL)<br>一档跨度 = G48(2L) − G48(L)</div>
<h2>03　怎样理解高光和峰值</h2><p>从 −10 EV 开始每 0.01 EV 采样至 +6.41 EV，再加网格末端约 +6.416 EV。峰值是离散采样最大绝对值。原厂参考未作截顶，佳能与尼康末端超过 1023 的部分只是公式计算值。实际 10-bit 文件不能存储超出 1023 的整数。</p>
<h2>04　拿原片复核</h2><p>固定灯光、曝光与白平衡，拍原厂 V-Log 和目标曲线各两段。先确认数据电平，再在无显示变换下取灰块中心多帧中位数。先检查同模式重复波动，再比较不同模式。屏幕 RGB 码值不等于场景反射率。</p>
<h2>数据出处</h2><p>项目源表为 lc3curve_multi.c 与 lc3curve_curves.h。logcurve_fit.py 记录 ARRI LogC3 EI 800、LogC4、RED Log3G10、Sony S-Log3、Canon Log 3、Nikon N-Log、DJI D-Log 公式与 k。松下 V-Log 对照采用原厂表及 V-Log 公式。详细数值见配套 curves.csv、stops.csv。</p>''')
style="""<!doctype html><html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>SwitchLog · 曲线研究手册</title>
<style>*{box-sizing:border-box}body{margin:0;background:#e3ebed;color:#182f40;font:16px/1.75 'Microsoft YaHei',sans-serif}article,nav,details{max-width:820px;margin:22px auto;padding:40px;background:white}nav{position:sticky;top:0;z-index:2;background:#112735;color:white;padding:12px 22px;display:flex;flex-wrap:wrap;gap:16px}nav a{color:#b9ebdd}a{color:#006884;text-decoration:none}h1{font-size:30px;line-height:1.35;margin:17px 0}h2{font-size:19px;margin:16px 0 5px}h2 span,.info,.foot{font-size:14px;color:#506779;font-weight:400}p{margin:8px 0 14px}.bar{display:flex;justify-content:space-between;border-bottom:2px solid #21827c;padding-bottom:10px;color:#126e69;font:14px/1.5 Arial,sans-serif;letter-spacing:1px}img,svg{display:block;width:100%;height:auto}.wrap{overflow:auto}table{border-collapse:collapse;width:100%;font-size:14px;font-variant-numeric:tabular-nums;margin:12px 0}th,td{text-align:right;white-space:nowrap;border-bottom:1px solid #d4e0e3;padding:7px}th:first-child,td:first-child{text-align:left}th{background:#eaf2f3}.call{background:#e7f4f1;border-left:4px solid #1b857c;padding:14px 18px;margin:16px 0}.foot{border-top:1px solid #ccd8db;padding-top:9px;margin-top:22px;font-size:12px}summary{cursor:pointer;color:#006884;font-weight:bold}iframe{width:100%;height:85vh;border:0}details{padding:16px} @media(max-width:600px){article{padding:18px}h1{font-size:23px}.bar{font-size:11px}nav{font-size:13px;gap:10px}}
@page{size:A4;margin:0}@media print{body{background:white;font-size:15px;print-color-adjust:exact;-webkit-print-color-adjust:exact}nav,details{display:none}article{width:210mm;height:296mm;padding:12mm 14mm;margin:0;position:relative;break-after:page}article:last-of-type{break-after:auto}.foot{position:absolute;left:14mm;right:14mm;bottom:10mm}h1{font-size:28px}h2{margin-top:13px}.wrap{overflow:visible}}</style>"""
viewer=(OUT/'曲线对比.html').read_text(encoding='utf8')
nav='<nav><a href="#p1">总览</a><a href="#p2">叠图</a><a href="#p3">分配</a><a href="#p4">逐条详解</a><a href="#p12">方法</a><a href="#tool" onclick="document.querySelector(\'details\').open=true">交互读数 ↗</a></nav>'
tool='<details id="tool"><summary>展开交互工具，拖动曝光查看读数</summary><iframe title="曲线对比" srcdoc="'+html.escape(viewer,quote=True)+'"></iframe></details>'
(dest/'SwitchLog曲线手册.html').write_text(style+nav+tool+''.join(pages)+'</html>',encoding='utf8')
