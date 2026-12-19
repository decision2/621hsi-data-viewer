"""Build the four-page illustrated Windows guide and the companion Markdown."""
from pathlib import Path
import os
from functools import lru_cache

from reportlab.lib.colors import HexColor
from reportlab.lib.pagesizes import A4
from reportlab.lib.utils import ImageReader
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.pdfgen.canvas import Canvas

HERE = Path(__file__).resolve().parent
ASSETS = HERE / "assets" / "V4.1.1"
GUIDE = HERE / "光谱轻览_简明使用说明"
W, H = A4
L, R = 36, W - 36
span = R - L
ink, muted = "#142E44", "#465F72"
teal, soft, line = "#006C72", "#EAF6F5", "#CCDCE3"
accent, white = "#D74426", "#FFFFFF"
for name, font in (("regular", "msyh.ttc"), ("bold", "msyhbd.ttc")):
    pdfmetrics.registerFont(TTFont(name, str(Path(os.environ["WINDIR"]) / "Fonts" / font), subfontIndex=0))
pdf = Canvas(str(GUIDE.with_suffix(".pdf")), pagesize=A4, pageCompression=1)
pdf.setTitle("光谱轻览使用说明 | HSI Lite 4.1.1 | 0352 样品板示例")
pdf.setAuthor("HSI Lite")
md = ["# 光谱轻览使用说明 · HSI Lite 4.0", ""]
nav = ["看图", "取谱", "样本", "导出"]


def label(x, y, s, size=11, color=ink, bold=False, align="left", limit=None):
    font = "bold" if bold else "regular"
    width = pdfmetrics.stringWidth(s, font, size)
    if limit and width > limit + 0.2:
        raise ValueError(f"{s} needs {width:.1f} pt, has {limit:.1f} pt")
    start = x - {"left": 0, "center": 0.5, "right": 1}[align] * width
    assert 0 <= start <= W - width + .1, (s, start, width)
    pdf.setFont(font, size)
    pdf.setFillColor(HexColor(color))
    pdf.drawString(start, H-y, s)


def box(x, top, width, height, color=None, outline=None, radius=0, weight=0.6):
    if color:
        pdf.setFillColor(HexColor(color))
    if outline:
        pdf.setStrokeColor(HexColor(outline))
    pdf.setLineWidth(weight)
    pdf.roundRect(x, H-top-height, width, height, radius, fill=bool(color), stroke=bool(outline))


def rule(x, y, width, color=line, weight=.7):
    pdf.setStrokeColor(HexColor(color))
    pdf.setLineWidth(weight)
    pdf.line(x, H-y, x+width, H-y)


def badge(x, y, number, r=9, color=teal):
    pdf.setFillColor(HexColor(color))
    pdf.circle(x, H-y, r, fill=1, stroke=0)
    label(x, y+.38*r, str(number), r*1.11, white, True, "center")


@lru_cache(None)
def bitmap(path):
    return ImageReader(str(path))


def view(file, x, y, width, crop=None, marks=(), border=True):
    # Clip in PDF space. Keep the original captures unmodified.
    img = bitmap(ASSETS / file)
    iw, ih = img.getSize()
    x0, y0, x1, y1 = crop or (0, 0, iw, ih)
    assert 0 <= x0 < x1 <= iw and 0 <= y0 < y1 <= ih
    scale = width/(x1-x0)
    height = (y1-y0)*scale
    pdf.saveState()
    clip = pdf.beginPath()
    clip.rect(x, H-y-height, width, height)
    pdf.clipPath(clip, fill=0, stroke=0)
    pdf.drawImage(img, x-x0*scale, H-y-(ih-y0)*scale, iw*scale, ih*scale)
    pdf.restoreState()
    if border:
        box(x, y, width, height, outline=line)
    for rect, number, loc in marks:
        left, top, right, bottom = rect
        box(x+(left-x0)*scale, y+(top-y0)*scale, (right-left)*scale, (bottom-top)*scale,
            outline=accent, weight=1.25, radius=2)
        if number:
            badge(x+(loc[0]-x0)*scale, y+(loc[1]-y0)*scale, number, 7.6, accent)
    return y+height


def md_img(alt, asset):
    md.extend([f"![{alt}](assets/V4.1.1/{asset})", ""])


def page(no, heading):
    if no > 1:
        pdf.showPage()
        md.extend(["<!-- pagebreak -->", ""])
    pdf.bookmarkPage("page"+str(no))
    pdf.addOutlineEntry(heading, "page"+str(no))
    md.extend(["## "+heading, ""])
    label(L, 37, "光谱轻览", 12, teal, True)
    label(L+62, 36.5, "HSI LITE   /   V4.1.1", 9, muted, True)
    for i, tab in enumerate(nav):
        x=R-3*49-17+49*i
        label(x, 37, tab, 9.8, teal if i==no-1 else muted, i==no-1, "center")
        pdf.linkRect("", "page"+str(i+1), (x-20,H-47,x+20,H-20), relative=0, thickness=0)
        if i==no-1:
            rule(x-16, 45, 32, teal, 1.8)
    rule(L, 49, span)
    label(L, 89, heading, 23, ink, True)
    rule(L, 797, span)
    label(L, 816, "光谱轻览  /  简明使用说明", 9, muted)
    label(R, 816, f"0{no}   /   04", 9.5, teal, True, "right")


def step(num, top, name, detail="", x=L):
    badge(x+9, top-4.5, num, 9, accent)
    label(x+26, top, name, 12, ink, True)
    if detail:
        label(x+120, top, detail, 10.8, muted, limit=R-x-120)
    md.extend([f"**{num}. {name}**  {detail}".rstrip(), ""])


def section(y, name):
    label(L, y, name, 13.5, teal, True)
    md.extend(["### "+name, ""])


def copy(y, text, x=L, max_width=span, size=11, color=ink):
    label(x, y, text, size, color, limit=max_width)
    md.extend([text, ""])


def note(y, title, text):
    box(L, y, span, 45, soft, radius=5)
    label(L+13, y+27, title, 10.8, teal, True, limit=92)
    label(L+112, y+27, text, 10.2, ink, limit=span-125)
    md.extend([f"> **{title}**　{text}", ""])


# 1. Open, inspect the image and read the selected band.
page(1, "打开图像，切换波段")
step(1, 126, "解压后双击程序")
copy(149, "适用于 Windows 10 / 11 的 64 位系统。", size=10.8)
box(R-216,108,216,50,soft,radius=6)
label(R-108,138,"HSIViewer-V4-x64.exe",13,teal,True,"center")
md.extend(["运行 **HSIViewer-V4-x64.exe**。",""])
rule(L, 179, span)
step(2, 205, "打开文件夹", "点击工具栏的「打开文件夹…」，也可以直接拖入数据目录。")
step(3, 236, "选择目录", "本例选择桌面的「测试数据」文件夹。换用自己的数据时，选采集目录。")
step(4, 267, "点击确定", "软件会搜索子文件夹。本例在 zkday1_pre 中找到 0352 至 0355 四组。")
view("open.png", L, 289, span, (6,45,1238,643), [
    ((114,54,225,88), 2, (102,70)),
    ((13,161,239,188), 5, (221,205)),
    ((748,135,883,167), 6, (816,117)),
    ((1031,169,1099,209), 7, (1115,189)),
    ((260,610,515,633), None, None)])
md_img("桌面测试数据的 0352 样品板，B190 单波段反射率读数", "open.png")
step(5, 565, "选择数据", "在左侧选中要查看的数据，图中以「0352 反射率文件」为例。")
step(6, 592, "选择读数", "本例选「值：反射率」。没有可用的反射率数据时查看 RAW 原始值。")
step(7, 625, "拖动波段滑条", "选「单波段灰度」，拖到第 190 波段。用滚轮放大，左键拖动平移。")
rule(L, 649, span)
view("open.png", L, 677, 218, (258,609,523,634), border=False)
label(L+235, 682, "把鼠标移到图像上，读左下角的数值。", 10.5, ink)
label(L+235, 699, "左上孔的像素 (285, 78) 在 B190 的反射率为 0.655。", 10.5, muted)
md.extend(["把鼠标移到图像上，左下角显示坐标、波段和数值。左上孔的像素 (285, 78) 在 B190 的反射率为 0.655。", ""])
note(733, "文件信息", "左下「文件信息」显示尺寸和波长。点「详情」查看完整路径和校准参数。")

# 2. Draw selections and interpret one measured example.
page(2, "固定选点与区域取谱")
step(8, 124, "固定选点", "用下拉框选择下列工具。整板取谱可直接用第 3 页的「自动圆孔 ROI」。")
view("roi.png", L, 149, 228, (561,244,927,598))
md_img("青色 P1、橙色矩形 ROI1 和紫色圆形 ROI2 与下方曲线同色", "roi.png")
x = L+249
for y, name, detail, hue in [
        (169,"P1   固定选点","单击左上孔中心，查看该像素的完整光谱。","#007F96"),
        (234,"ROI1   矩形 ROI","在第二排中间孔内，从一角拖到对角。","#BF5800"),
        (299,"ROI2   圆形 ROI","在第三排右孔内，从外接框左上角拖到右下角。","#7542B0")]:
    rule(x, y-4, 19, hue, 2.6)
    label(x+26, y, name, 12, hue, True)
    copy(y+23, detail, x, R-x, 10.7)
    md[-2]=f"**{name}**　{detail}"
rule(x, 343, R-x)
copy(366, "选区避开孔壁和背景。点和 ROI 合计最多 20 个。", x, R-x, 10.5, muted)
note(387, "误选了", "点「撤销选点」或按 Ctrl+Z 撤回最后一次操作。「清空曲线」会移除全部选区。")
section(461, "点曲线，定位样本")
copy(483, "在「样本信息」中导表并应用。点曲线，或点图例编号，图中对应选区会亮起黄框。",size=10.6)
view("focus.png", L, 499, span, (6,613,1238,913))
md_img("以 PL01 演示选中 ROI3 后的样本信息、加粗曲线与逐波段数值", "focus.png")
copy(648, "以 PL01 为例，点 ROI3 后左侧「选中样本」显示管号 N-0185、袋号 01L 等，文件信息保持不变。",size=10.6)
copy(673, "右表跟随选中的曲线。点图内空白取消高亮，右表回到最后一个选区。导出仍包含全部选区。",size=10.6)
copy(698, "横轴为波长或波段，纵轴为所选读数。ROI 曲线取有效像素均值，SD 表示孔内读数的离散程度。",size=10.4)
copy(745, "在曲线上滚动缩放，按住左键平移，双击或点「恢复全图」复位。", size=10.6)
copy(770, "点「SNV 全波段」设波长范围，如 990–1700。点「预处理 · SNV」切换原始与标准化曲线。", size=10.8)

# 3. Automatic batch and label workflow.
page(3, "自动圈孔与样本对应")
view("open.png", L, 108, 182, (110,48,361,94), [((230,54,356,88),None,None)])
copy(130, "选孔壁清晰的波段，点「自动圆孔 ROI」。本例用 B190。", L+195, span-195, 10.6)
view("plate.png", L, 159, 365)
md_img("0352 自动识别 12 个圆孔，中列顶部为 8、底部为 5，半径 15 像素", "plate.png")
x=L+382
for y,title,lines in [
        (177,"核对编号",["左列从上到下 1–4。","中列从下到上 5–8。","右列从上到下 9–12。"]),
        (257,"调整半径",["输入像素数或拖动滑条，","让圆框避开孔壁和阴影。","示例用 15 像素。"]),
        (337,"应用并取谱",["取消勾选可跳过个别孔，","其余孔号保持不变。","确认后查看每孔平均光谱。"])]:
    label(x,y,title,12.2,teal,True)
    md.extend(["**"+title+"**　"+"".join(lines), ""])
    for i,t in enumerate(lines):
        label(x,y+19+i*16,t,10.2,ink,limit=R-x)
note(413,"已有选区时","「替换并取谱」会替换之前的选区。按 Ctrl+Z 可整批撤回，恢复之前的选区。")
section(489, "按实际板号导入")
copy(512,"点「样本信息」→「读取对应表…」，在「板孔信息导入」中选表。下图的 PL01 仅演示表格格式。", size=10.5)
view("map.png", L, 527, span, (0,64,924,265), marks=[
    ((169,73,292,106),None,None), ((352,114,433,144),None,None), ((13,205,896,236),None,None)])
md_img("PL01 对应表，第 1 孔为 ROI1、管编号 K-0013、袋号 K61", "map.png")
copy(666,"每页显示 10 行。点「下一页」核对第 11、12 孔，再点「应用到本次会话」。",size=10.7)
section(701, "手动填写")
copy(725,"按图上编号填 P1、ROI1 等。选袋号 01H 会带出「金龙鱼」「高筋」，再填「内容」。",size=10.7)
copy(747,"「复制上行」可复用样本信息，管编号仍需逐行填写。点「保存对应表…」可留待下次使用。",size=10.7)
copy(770,"只检出相邻两列时，核对并选择「左列＋中列」或「中列＋右列」。漏检时可换波段再试。",size=10.6,color=muted)

# 4. Show the two export workflows.
page(4, "单图导出与批量导出")
step(9, 124, "选择导出方式", "单张图用「导出数据」。整批反射率文件可直接点「批量导出」。")
view("roi.png", L, 140, 222, (554,48,874,93), [((661,54,760,88),None,None), ((765,54,864,88),None,None)])
copy(160, "批量导出无需预先开图或手动画 ROI。", L+237, span-237,10.6)
section(196,"批量匹配与核对")
copy(217,"选数据、板表和保存目录。填起始编号、板号与半径，点「扫描并匹配」。自动选波段后，同规格沿用。",size=10.2)
view("batch.png",L,231,span,(12,38,757,418),[((136,192,424,234),None,None),((442,285,701,332),None,None)])
md_img("批量导出窗口，扫描阶段按对应表预计 48 孔，实际以识别结果为准","batch.png")
copy(518,"换光照时选「重新优选」再扫描。选「手动」可指定波段。每张板独立定位，仍导出完整光谱。",size=10.6)
copy(539,"顺序为 FF1 → PL01–14 → FF2 → PL15–29 → FF3。无平场板勾「仅 PL」。核对后点「开始批量导出」。",size=10.1)
note(552,"断号不顺延","0854 对应 FF1，0855 对应 PL01。即使缺 0855，0856 仍对应 PL02。不接 YPL。")
copy(620,"「暂停」会等已分配的板完成。点「继续」恢复。修复异常后点「重试异常」，核对后另存到新目录。",size=10)
copy(641,"点「SNV 全波段」填起止波长，按文件单位含两端。仅用区间内数据标准化，反射率另存全谱。",size=10.4)
copy(662,"查「批量处理记录.csv」的超范围提示和「待手动处理.csv」。逐板核对标注图，预计孔数以表为准。",size=10)
section(693,"单张图导出")
copy(717,"选点或圈孔后点「导出数据」，核对样本信息，勾选确认，再点「确认并导出…」。",size=10.6)
copy(740,"单图默认多存逐波段统计。开启 SNV 时另存曲线和 CSV。只保存无标注图像可按 Ctrl+Shift+S。",size=10.2)
copy(765,"FF1、FF2、FF3 均为 12 孔 K61 核查面粉，管号留空。示例映射仅演示，请按实际扫描记录核对。",size=10.3,color=muted)
pdf.save()
GUIDE.with_suffix(".md").write_text("\n".join(md), encoding="utf-8")
print(GUIDE.with_suffix(".pdf"))
