from pathlib import Path
from docx import Document
from docx.shared import Inches, Pt, RGBColor
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.enum.table import WD_TABLE_ALIGNMENT, WD_CELL_VERTICAL_ALIGNMENT

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'docs';OUT.mkdir(exist_ok=True)
doc=Document();sec=doc.sections[0]
sec.page_width=Inches(8.5);sec.page_height=Inches(11)
sec.top_margin=sec.bottom_margin=sec.left_margin=sec.right_margin=Inches(1)
sec.header_distance=sec.footer_distance=Inches(.45)
for name in ['Normal','Title','Heading 1','Heading 2','List Bullet','List Number','Footer','Header']:
    style=doc.styles[name];style.font.name='Times New Roman';style.font.size=Pt(12);style.font.color.rgb=RGBColor(0,0,0)
    rf=style.element.get_or_add_rPr().get_or_add_rFonts()
    for key in ['asciiTheme','hAnsiTheme','eastAsiaTheme','cstheme']:rf.attrib.pop(qn('w:'+key),None)
    rf.set(qn('w:ascii'),'Times New Roman');rf.set(qn('w:hAnsi'),'Times New Roman');rf.set(qn('w:eastAsia'),'SimSun')
    pf=style.paragraph_format;pf.line_spacing=1.1;pf.space_before=Pt(0);pf.space_after=Pt(6)
for name,size in [('Title',18),('Heading 1',15),('Heading 2',12)]:
    style=doc.styles[name];style.font.size=Pt(size);style.font.bold=True
    style.paragraph_format.keep_with_next=True
    style.paragraph_format.space_before=Pt(12 if name!='Title' else 0)
    style.paragraph_format.space_after=Pt(6)
for border in doc.styles['Title'].element.xpath('./w:pPr/w:pBdr/w:bottom'):border.set(qn('w:val'),'nil')
fp=sec.footer.paragraphs[0];fp.style=doc.styles['Footer'];fp.add_run('光谱轻览 HSI Lite 1.4 使用指南')
tab=OxmlElement('w:ptab')
for k,v in [('alignment','right'),('relativeTo','margin'),('leader','none')]:tab.set(qn('w:'+k),v)
fp.add_run()._r.append(tab);field=OxmlElement('w:fldSimple');field.set(qn('w:instr'),'PAGE');fp._p.append(field)
plain=[]
def p(text,style=None):
    item=doc.add_paragraph(text,style);plain.append(text);return item
def h(text):return p(text,'Heading 1')
def table(head,rows,widths):
    t=doc.add_table(rows=1,cols=len(head));t.autofit=False;t.alignment=WD_TABLE_ALIGNMENT.CENTER
    for c,w in zip(t.columns,widths):c.width=Inches(w)
    for j,txt in enumerate(head):t.rows[0].cells[j].text=txt
    repeat=OxmlElement('w:tblHeader');t.rows[0]._tr.get_or_add_trPr().append(repeat)
    for data in rows:
        for cell,txt in zip(t.add_row().cells,data):cell.text=txt
    for i,row in enumerate(t.rows):
        for j,cell in enumerate(row.cells):
            cell.width=Inches(widths[j]);cell.vertical_alignment=WD_CELL_VERTICAL_ALIGNMENT.CENTER
            pr=cell._tc.get_or_add_tcPr();borders=OxmlElement('w:tcBorders')
            for edge in ['top','left','bottom','right']:
                tag=OxmlElement('w:'+edge);tag.set(qn('w:val'),'single');tag.set(qn('w:sz'),'4');tag.set(qn('w:color'),'D9D9D9');borders.append(tag)
            pr.append(borders)
            if i==0:
                shade=OxmlElement('w:shd');shade.set(qn('w:fill'),'E7EBEF');pr.append(shade)
            for paragraph in cell.paragraphs:
                paragraph.paragraph_format.space_after=Pt(4);paragraph.paragraph_format.space_before=Pt(4)
                paragraph.paragraph_format.line_spacing=1.05
                for run in paragraph.runs:
                    run.bold=i==0;run.font.name='Times New Roman';run.font.size=Pt(12)
                    run._r.get_or_add_rPr().get_or_add_rFonts().set(qn('w:eastAsia'),'SimSun')
    plain.append(' / '.join(head))
    plain.extend('：'.join(row) for row in rows)
    doc.add_paragraph().paragraph_format.space_after=Pt(0)
def page():doc.add_page_break();plain.append('\n')

p('光谱轻览使用指南','Title')
p('适用版本：HSI Lite 1.4　　更新日期：2026年12月10日')
p('常用流程：打开数据，拖滑条选波段，平移查值；需要完整光谱时，再固定选点或框选 ROI。平时建议使用“值：反射率”和“均值±SD”。')
h('1　启动和打开数据')
p('先将便携 ZIP 完整解压，再运行程序。无需安装 Python、.NET 或 ENVI，也不需要联网。')
table(['程序','适用电脑'],[
    ('HSIViewer-Win32.exe','32 位和 64 位 Windows；不清楚系统位数时先用此版。'),
    ('HSIViewer-Win64.exe','64 位 Windows。')],[2.05,4.45])
p('点击“打开文件夹”，选择 240114。程序会扫描子文件夹，左侧默认列出样本数据。选中列表项目即可打开；切换“全部数据”或“白板 / 暗场”可查看参考文件。')
p('也可点击“打开文件…”选择 HDR、RAW 或 DAT，或直接把文件、文件夹拖进窗口。打开单个文件后需要浏览其他样本时，再使用“打开文件夹”。')
h('2　用 0047 样本完成第一次查看')
for text in [
    '在列表选“0047 原始数据”，或打开 capture 文件夹中的 test_plastic_emptyname_0047.raw。',
    '保持“单波段灰度”和默认“平移 / 查值”，拖动波段滑条，观察材料的明暗变化。',
    '选择“值：反射率”，把鼠标移到塑料样片内部，在图像底部读取坐标、当前波段和反射率。',
    '切换“框选 ROI”，在同一种材料内部拖出矩形，再选择“均值±SD”查看平均光谱与区域差异。',
    '需要保存数值时点击“导出光谱 CSV”；需要保存当前显示图时点击“导出图像”。'
]:p(text,'List Number')

page();h('3　图像、波段与鼠标操作')
table(['工具或动作','作用'],[
    ('平移 / 查值（默认）','左键拖动平移。鼠标移入图像即查值，单击不会新增光谱点。'),
    ('固定选点','选择此工具后左键单击，固定该点并提取完整光谱。'),
    ('框选 ROI','选择此工具后左键拖框，计算区域内各波段的均值与 SD。'),
    ('滚轮、右键、中键','滚轮缩放；右键或中键拖动也可平移。'),
    ('适应、双击、1:1、旋转','“适应”或双击恢复适应窗口；1:1 按原始像素比例显示；旋转每次顺时针 90°。')],[1.65,4.85])
p('拖动波段滑条即可实时切换图像；滑条两侧按钮逐波段微调。滑条获得焦点后，也可使用键盘左右方向键。波段下拉框显示波段序号及对应波长数值，选择后自动更新。')
p('波段序号从 1 开始；x 是列、y 是行，从 0 开始。旋转只改变显示方向，查值和 ROI 坐标仍按原始数据记录。RGB 模式下，鼠标查值对应 R 通道所用波段。')
h('4　对比度拉伸和查值的区别')
p('“2–98% 拉伸”使用采样数据的约第 2、98 百分位作为显示黑白端点，突出主体细节。“采样范围拉伸”使用采样最小值和最大值。两者均只影响显示，不修改原始值、反射率、光谱或导出 CSV 数值。')
p('图像底部显示的是原始分辨率数据的数值，不是屏幕上 0–255 的灰度。选择“值：反射率”时按配套反射率数据读取；选择“值：RAW/原始值”时按当前打开文件读取。')
p('数值类型下拉框控制鼠标查值、光谱和表格；图像的数据源仍由左侧选中的文件决定。需要观看反射率图像时，请打开对应的 REFLECTANCE 数据文件。')
p('拖滑条时使用内存中的小预览，松开后恢复正常预览。大图正常预览最长边约为 2048；鼠标查值、固定选点和 ROI 均读取原始分辨率数据。')

page();h('5　光谱曲线、反射率与 SD')
p('完整光谱的横轴是头文件中的波长数值；无波长时使用波段序号。纵轴根据“值”选项显示原始存储值或反射率。切换图像波段会移动曲线竖线、圆点和表格定位，已提取的完整光谱保持不变。')
table(['数值类型','数据含义'],[
    ('值：反射率（优先）','使用已有反射率文件并按头文件因子换算。这批反射率文件的因子为 10000，不显示百分比。'),
    ('值：RAW/原始值','读取当前文件的存储值。打开 RAW 时为原始采集数值；打开 DAT 时为该 DAT 自身的存储值。')],[1.65,4.85])
p('打开 RAW 时，软件会匹配同目录的 REFLECTANCE_同名 HDR/DAT，并核对尺寸、波段和波长。同坐标的反射率取自该文件。没有配套反射率时保持原始值并提示；软件本身不执行白板、暗场校正。')
table(['统计显示','适合怎样使用'],[
    ('均值','固定点显示该像素光谱；ROI 显示区域平均光谱。适合先看曲线形状。'),
    ('均值±SD','均值曲线旁显示半透明标准差带。适合同时看材料特征和区域均匀性。'),
    ('仅 SD','单独显示每个波段的区域总体标准差。适合寻找区域差异较大的波段。')],[1.65,4.85])
p('SD 是标准差，逐波段衡量 ROI 内各像素的分散程度。例如平均反射率为 0.40、SD 为 0.02 时，“均值±SD”显示 0.38 至 0.42；这不是所有像素的范围，也不是均值的置信区间。')
p('比较材料时，在同一种材料内部取 ROI，避开边缘、背景、明显阴影和高光。SD 大可能来自材料混合、光照差异或噪声，需要结合图像判断。单像素的区域 SD 为 0，不代表仪器没有噪声。')
p('最多保留 6 条光谱，超过后移除最早一条；颜色对应图像上的点或框。右侧表格始终显示最新一条的均值和 SD，单位随数值类型切换。“清空曲线”重新开始，打开新数据也会清空原曲线。')

page();h('6　保存结果与移动到其他电脑')
p('点击“导出光谱 CSV”，保存当前全部固定点和 ROI 的各波段数据。文件含数据来源、坐标、ROI 尺寸、波长、均值、总体 SD 和有效像素数；有缩放因子时同时提供存储值和缩放后的值。')
p('CSV 使用带 BOM 的 UTF-8 编码，可用 Excel 或文本工具打开。开头是元信息，数据表从 Band,Wavelength 行开始。“仅 SD”等统计显示选项不减少导出列。切换数值类型后，CSV 使用相应的数据来源。')
p('“导出图像”保存当前波段组合和旋转方向的 PNG 预览，不包含界面、查值文字、点框或光谱曲线。它是显示图，不是原始高光谱立方体；清晰预览生成后再导出。')
p('移动到其他电脑时，拷贝整个便携文件夹及完整数据目录。保留数据原有层级，将 HDR、RAW/DAT、采集 LOG 和配套 REFLECTANCE 文件一起移动。')
h('7　常见问题')
table(['遇到的情况','处理或解释'],[
    ('鼠标点击后没有光谱','默认工具是平移 / 查值。要新增曲线，切换“固定选点”或“框选 ROI”。'),
    ('无法选择反射率','确认已有对应 REFLECTANCE HDR/DAT，并保留目录、名称及配套文件。没有可用文件时先查看原始值。'),
    ('SD 为 0 或范围很大','单像素 SD 为 0；区域很宽时检查是否框入背景、边缘、高光或不同材料。'),
    ('滑条拖动时略模糊','正在使用小预览，松开后恢复正常预览；数值和 ROI 统计仍使用原始分辨率。'),
    ('提示主 HDR 参数推断','0043、0044、0039、0041 的部分主 RAW 缺 HDR；程序按同组参考头文件、字节数及可用 LOG 推断并标注。'),
    ('波长单位未声明','这批 HDR 未写单位；软件保留 900–1696.43 的原始数值，没有自行补写 nm。')],[1.65,4.85])
p('目标系统为 Windows 7，建议屏幕 1024×768 或更高、100% 显示缩放。两版程序已完成当前电脑上的数据与功能验证；Windows 7 的实际运行情况仍需在目标电脑确认。软件不改写源数据文件。')

doc.core_properties.title='光谱轻览 HSI Lite 1.4 使用指南'
doc.core_properties.subject='启动、图像查看、鼠标查值、ROI、反射率、SD 与导出'
doc.core_properties.author='';doc.core_properties.last_modified_by=''
doc.save(OUT/'HSIViewer_User_Guide_1.4.docx')
(OUT/'HSIViewer_User_Guide_1.4.txt').write_text('\r\n\r\n'.join(plain),encoding='utf-8-sig')
print('Created DOCX and UTF-8 text guide')
