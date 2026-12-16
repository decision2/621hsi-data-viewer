"""Convert the Markdown manual into a Chinese, font-embedded A4 PDF."""
from pathlib import Path
import re,html,shutil
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import SimpleDocTemplate,Paragraph,Spacer,Table,TableStyle,PageBreak,KeepTogether
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib import colors
from reportlab.lib.enums import TA_LEFT
from reportlab.lib.pagesizes import A4

root=Path(__file__).resolve().parents[1]
source=root/'docs/光谱轻览_使用说明.md'
out=root/'output/pdf';out.mkdir(parents=True,exist_ok=True)
pdf=out/'光谱轻览_使用说明.pdf'
pdfmetrics.registerFont(TTFont('YaHei',r'C:\Windows\Fonts\msyh.ttc',subfontIndex=0))
pdfmetrics.registerFont(TTFont('YaHeiBold',r'C:\Windows\Fonts\msyhbd.ttc',subfontIndex=0))
pdfmetrics.registerFontFamily('YaHei',normal='YaHei',bold='YaHeiBold',italic='YaHei',boldItalic='YaHeiBold')
ink=colors.HexColor('#23364d');muted=colors.HexColor('#627386');accent=colors.HexColor('#177b8c')
body=ParagraphStyle('body',fontName='YaHei',fontSize=10.1,leading=16.4,spaceAfter=7,textColor=ink,wordWrap='CJK')
styles={
 1:ParagraphStyle('title',parent=body,fontName='YaHeiBold',fontSize=23,leading=32,spaceAfter=12),
 2:ParagraphStyle('section',parent=body,fontName='YaHeiBold',fontSize=16,leading=23,spaceBefore=10,spaceAfter=12,textColor=accent,keepWithNext=True),
 3:ParagraphStyle('subsection',parent=body,fontName='YaHeiBold',fontSize=11.6,leading=18,spaceBefore=8,spaceAfter=7,keepWithNext=True),
}
cell=ParagraphStyle('cell',parent=body,fontSize=9.1,leading=14.2,spaceAfter=0)
head=ParagraphStyle('tablehead',parent=cell,fontName='YaHeiBold',textColor=colors.white)
liststyle=ParagraphStyle('list',parent=body,leftIndent=14,firstLineIndent=-14,spaceAfter=5)

def inline(t):
    t=html.escape(t)
    t=re.sub(r'`([^`]+)`',r'<font color="#425c75">\1</font>',t)
    t=re.sub(r'\*\*([^*]+)\*\*',r'<b>\1</b>',t)
    return t

lines=source.read_text(encoding='utf-8').splitlines();story=[];i=0
while i<len(lines):
    line=lines[i].strip()
    if not line:i+=1;continue
    if line=='<!-- pagebreak -->':story.append(PageBreak());i+=1;continue
    match=re.match(r'^(#{1,3}) (.*)',line)
    if match:story.append(Paragraph(inline(match[2]),styles[len(match[1])]));i+=1;continue
    if line.startswith('|'):
        raw=[]
        while i<len(lines) and lines[i].strip().startswith('|'):
            row=[v.strip() for v in lines[i].strip().strip('|').split('|')]
            if not all(re.fullmatch(r':?-+:?',v.replace(' ','')) for v in row):raw.append(row)
            i+=1
        cols=len(raw[0]);width=A4[0]-84
        widths=([width*.31,width*.69] if cols==2 else [width*.22,width*.33,width*.45])
        data=[[Paragraph(inline(v),head if n==0 else cell) for v in row] for n,row in enumerate(raw)]
        table=Table(data,colWidths=widths,repeatRows=1,hAlign='LEFT')
        table.setStyle(TableStyle([
            ('BACKGROUND',(0,0),(-1,0),accent),('ROWBACKGROUNDS',(0,1),(-1,-1),[colors.HexColor('#f0f5f8'),colors.white]),
            ('VALIGN',(0,0),(-1,-1),'TOP'),('LEFTPADDING',(0,0),(-1,-1),7),('RIGHTPADDING',(0,0),(-1,-1),7),
            ('TOPPADDING',(0,0),(-1,-1),6),('BOTTOMPADDING',(0,0),(-1,-1),6),
            ('LINEBELOW',(0,0),(-1,0),.5,accent),('LINEBELOW',(0,1),(-1,-1),.3,colors.HexColor('#dbe4eb')),
        ]));story.extend([table,Spacer(1,10)]);continue
    if re.match(r'^(\d+\. |\- )',line):
        t=re.sub(r'^- ','• ',line);story.append(Paragraph(inline(t),liststyle));i+=1;continue
    text=[line];i+=1
    while i<len(lines) and lines[i].strip() and not re.match(r'^(#|\||\d+\. |\- |<!--)',lines[i].strip()):text.append(lines[i].strip());i+=1
    story.append(Paragraph(inline(' '.join(text)),body))

def decorate(canvas,doc):
    w,h=A4;canvas.saveState();canvas.setStrokeColor(colors.HexColor('#d7e1e9'));canvas.setLineWidth(.5)
    canvas.line(42,h-31,w-42,h-31);canvas.line(42,32,w-42,32)
    canvas.setFont('YaHei',8);canvas.setFillColor(muted)
    canvas.drawString(42,h-23,'光谱轻览 HSI Lite 3.5 · 使用说明')
    canvas.drawString(42,20,'离线高光谱查看器  |  2026-12-11')
    canvas.drawRightString(w-42,20,str(doc.page));canvas.restoreState()

doc=SimpleDocTemplate(str(pdf),pagesize=A4,rightMargin=42,leftMargin=42,topMargin=47,bottomMargin=44,
 title='光谱轻览 HSI Lite 3.5 使用说明',author='HSI Lite',subject='单波段查看、像素查询、反射率、ROI 与 SD')
doc.build(story,onFirstPage=decorate,onLaterPages=decorate)
print(pdf)
