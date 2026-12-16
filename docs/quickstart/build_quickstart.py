"""Render the two-page, illustrated quick-start guide from Markdown."""

from pathlib import Path
import html
import re

from reportlab.lib import colors
from reportlab.lib.pagesizes import A4
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.utils import ImageReader
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import Flowable, PageBreak, Paragraph, SimpleDocTemplate

FOLDER = Path(__file__).resolve().parent
GUIDE = FOLDER / "光谱轻览_简明使用说明.md"
PDF = GUIDE.with_suffix(".pdf")
INK = colors.HexColor("#23364d")
ACCENT = colors.HexColor("#176775")
MUTED = colors.HexColor("#627386")
BORDER = colors.HexColor("#d7e1e9")

# Show the marked controls at a readable size without altering the source images.
VIEWS = {
    "01_启动软件.png": (397, 192, 1268, 373),
    "02_打开文件夹.png": (3, 2, 796, 416),
    "03_选择数据和波段.png": (3, 2, 796, 319),
    "04_固定选点.png": (148, 144, 797, 497),
    "05_导出CSV.png": (3, 3, 796, 433),
}


class Screenshot(Flowable):
    def __init__(self, path, available_width):
        super().__init__()
        self.image = ImageReader(str(path))
        image_width, image_height = self.image.getSize()
        left, top, right, bottom = VIEWS[path.name]
        if not (0 <= left < right <= image_width and 0 <= top < bottom <= image_height):
            raise ValueError(f"Image view falls outside {path.name}")
        scale = available_width / (right - left)
        self.width = available_width
        self.height = (bottom - top) * scale
        self.image_x = -left * scale
        self.image_y = (bottom - image_height) * scale
        self.image_width = image_width * scale
        self.image_height = image_height * scale

    def draw(self):
        canvas = self.canv
        canvas.saveState()
        clip = canvas.beginPath()
        clip.rect(0, 0, self.width, self.height)
        canvas.clipPath(clip, stroke=0, fill=0)
        canvas.drawImage(
            self.image, self.image_x, self.image_y,
            width=self.image_width, height=self.image_height, mask="auto",
        )
        canvas.restoreState()
        canvas.saveState()
        canvas.setStrokeColor(BORDER)
        canvas.setLineWidth(0.55)
        canvas.rect(0, 0, self.width, self.height, fill=0)
        canvas.restoreState()


def inline(line):
    return re.sub(r"\*\*([^*]+)\*\*", r"<b>\1</b>", html.escape(line))


def footer(canvas, doc):
    left = doc.leftMargin + 6
    right = A4[0] - doc.rightMargin - 6
    canvas.saveState()
    canvas.setLineWidth(0.55)
    canvas.setStrokeColor(BORDER)
    canvas.line(left, 29, right, 29)
    canvas.setFont("YaHei", 8.5)
    canvas.setFillColor(MUTED)
    canvas.drawString(left, 16, "光谱轻览  ·  HSI Lite 3.11.1")
    canvas.drawRightString(right, 16, f"{doc.page} / 2")
    canvas.restoreState()


def main():
    pdfmetrics.registerFont(TTFont("YaHei", r"C:\Windows\Fonts\msyh.ttc", subfontIndex=0))
    pdfmetrics.registerFont(TTFont("YaHeiBold", r"C:\Windows\Fonts\msyhbd.ttc", subfontIndex=0))
    pdfmetrics.registerFontFamily("YaHei", normal="YaHei", bold="YaHeiBold")

    body = ParagraphStyle(
        "Body", fontName="YaHei", fontSize=10.4, leading=15.2,
        textColor=INK, wordWrap="CJK", spaceAfter=4,
    )
    title = ParagraphStyle(
        "Title", parent=body, fontName="YaHeiBold", fontSize=22, leading=27,
        spaceAfter=4, keepWithNext=True,
    )
    heading = ParagraphStyle(
        "Step", parent=body, fontName="YaHeiBold", fontSize=12.5, leading=17,
        spaceBefore=7, spaceAfter=2.5, textColor=ACCENT, keepWithNext=True,
    )
    note = ParagraphStyle(
        "Note", parent=body, fontSize=9.2, leading=14, textColor=MUTED,
        spaceBefore=6,
    )
    doc = SimpleDocTemplate(
        str(PDF), pagesize=A4, title="光谱轻览使用说明", author="HSI Lite",
        leftMargin=32, rightMargin=32, topMargin=29, bottomMargin=38,
    )

    story = []
    for source in GUIDE.read_text(encoding="utf-8").splitlines():
        line = source.strip()
        if not line:
            continue
        if line == "<!-- pagebreak -->":
            story.append(PageBreak())
        elif match := re.fullmatch(r"!\[[^\]]*\]\(([^)]+)\)", line):
            story.append(Screenshot(FOLDER / match[1], (doc.width - 12) * 0.92))
        elif line.startswith("# "):
            story.append(Paragraph(inline(line[2:]), title))
        elif line.startswith("## "):
            story.append(Paragraph(inline(line[3:]), heading))
        elif line.startswith("修改信息后"):
            story.append(Paragraph(inline(line), note))
        else:
            story.append(Paragraph(inline(line), body))

    doc.build(story, onFirstPage=footer, onLaterPages=footer)
    print(PDF)


if __name__ == "__main__":
    main()
