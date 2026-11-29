#!/usr/bin/env python3
"""Mote 用户手册构建脚本：Markdown -> HTML(pandoc) -> PDF(WeasyPrint)。

用法：
    python3 packaging/tools/make_user_manual.py [md路径] [输出pdf]

依赖：
    - pandoc（brew install pandoc）
    - WeasyPrint 70+（python3 -m pip install weasyprint；macOS 另需 brew install pango）
    - 中文字体使用系统「黑体-简 / Heiti SC」，PDF 内以 CID TrueType 子集嵌入

说明：
    - 缺失的截图会自动跳过，不生成破图；
    - 每章从新页开始，页眉页脚显示版本与「第 X 页 / 共 N 页」；
    - 版本与日期从手册页头读取，读不到时回落到 VERSION.txt 与当天日期。
"""
import re
import shutil
import subprocess
import sys
import tempfile
from datetime import date
from pathlib import Path
from string import Template

CSS_TEMPLATE = Template(
    """
@page {
  size: A4;
  margin: 22mm 20mm 20mm;
  @top-left {
    content: "Mote · 用户手册 v$version";
    font-family: "Heiti SC", "STHeiti", "Noto Sans SC", "Microsoft YaHei", sans-serif;
    font-size: 8pt; color: #718096; vertical-align: bottom; padding-bottom: 3mm;
  }
  @top-right {
    content: counter(page) " / " counter(pages);
    font-family: "Heiti SC", "STHeiti", "Noto Sans SC", "Microsoft YaHei", sans-serif;
    font-size: 8pt; color: #718096; vertical-align: bottom; padding-bottom: 3mm;
  }
  @bottom-center {
    content: "第 " counter(page) " 页 / 共 " counter(pages) " 页";
    font-family: "Heiti SC", "STHeiti", "Noto Sans SC", "Microsoft YaHei", sans-serif;
    font-size: 8pt; color: #718096; vertical-align: top; padding-top: 3mm;
  }
}
@page cover {
  margin: 0;
  @top-left { content: none; }
  @top-right { content: none; }
  @bottom-center { content: none; }
}
html { font-size: 10.5pt; }
#title-block-header { display: none; }
body {
  font-family: "Heiti SC", "STHeiti", "Noto Sans SC", "Microsoft YaHei", sans-serif;
  line-height: 1.72; color: #1a202c; margin: 0;
}
.cover {
  page: cover; height: 297mm; box-sizing: border-box;
  padding: 58mm 28mm 25mm; position: relative; page-break-after: always;
  background: linear-gradient(155deg, #0d2b4e 0%, #1a4f8b 58%, #2b6cb0 100%);
  color: #fff;
}
.cover-brand { font-size: 54pt; font-weight: 700; letter-spacing: 1pt; line-height: 1.1; }
.cover-rule { width: 68mm; height: 2.4pt; background: #7fb3e0; margin: 12mm 0 13mm; }
.cover-sub { font-size: 17pt; color: rgba(255,255,255,.92); }
.cover-meta { margin-top: 62mm; font-size: 10.5pt; line-height: 2; color: rgba(255,255,255,.86); }
.cover-meta p { margin: 0; }
.cover-foot { position: absolute; left: 28mm; bottom: 22mm; font-size: 9pt; color: rgba(255,255,255,.6); }
h2 {
  font-size: 20pt; color: #1a4f8b; margin: 0 0 10pt; padding-bottom: 4pt;
  border-bottom: 1.5pt solid #dbe7f3; page-break-before: always; page-break-after: avoid;
}
h2:first-of-type { page-break-before: avoid; }
h3 { font-size: 14pt; color: #1a4f8b; margin: 16pt 0 6pt; page-break-after: avoid; }
h4 { font-size: 11.5pt; color: #23445f; margin: 12pt 0 4pt; page-break-after: avoid; }
p { margin: 0 0 7pt; text-align: left; }
ul, ol { margin: 4pt 0 8pt 0; padding-left: 18pt; }
li { margin: 2pt 0; }
blockquote {
  margin: 8pt 0; padding: 6pt 10pt; background: #f5f8fc;
  border-left: 3pt solid #2b6cb0; color: #334e68;
}
blockquote p { margin: 0; }
a { color: #1a5fa8; text-decoration: none; }
table {
  width: 100%; border-collapse: collapse; margin: 8pt 0 12pt;
  font-size: 9.5pt; page-break-inside: avoid;
}
thead { display: table-header-group; }
tr { page-break-inside: avoid; }
th { background: #1a4f8b; color: #fff; font-weight: 600; text-align: left; }
th, td { border: 0.6pt solid #d6e0ea; padding: 4.5pt 6pt; vertical-align: top; }
tbody tr:nth-child(even) td { background: #f7fafd; }
pre {
  font-family: Menlo, Consolas, "Heiti SC", "Microsoft YaHei", monospace;
  font-size: 8.6pt; line-height: 1.5;
  background: #f6f8fa; border: 0.6pt solid #e2e8f0; border-radius: 3pt;
  padding: 7pt 9pt; white-space: pre-wrap; word-wrap: break-word;
  page-break-inside: avoid; margin: 6pt 0 10pt;
}
code {
  font-family: Menlo, Consolas, "Heiti SC", "Microsoft YaHei", monospace;
  font-size: 0.9em; background: #f2f4f7; padding: 0 2pt; border-radius: 2pt;
}
pre code { background: none; padding: 0; }
figure { margin: 10pt 0; text-align: center; page-break-inside: avoid; }
figure img { max-width: 100%; height: auto; }
figcaption { font-size: 9pt; color: #718096; margin-top: 4pt; }
img { max-width: 100%; height: auto; }
hr { border: none; border-top: 0.6pt solid #e2e8f0; margin: 10pt 0; }
"""
)

COVER_TEMPLATE = Template(
    """
<section class="cover">
  <div class="cover-brand">Mote</div>
  <div class="cover-rule"></div>
  <div class="cover-sub">用户手册 · User Manual</div>
  <div class="cover-meta">
    <p>C++20 原生 Markdown 编辑器</p>
    <p>macOS 14+ · Windows 10/11 · v$version</p>
    <p>最后更新：$date</p>
  </div>
  <div class="cover-foot">© 2026 Mote</div>
</section>
"""
)


def read_meta(md_path: Path, root: Path) -> tuple[str, str]:
    """从手册页头读取版本与日期，读不到时回落到 VERSION.txt 与当天日期。"""
    text = md_path.read_text(encoding="utf-8")
    m = re.search(r"\*\*Mote v(\d+\.\d+\.\d+)\*\*.*?最后更新\s*(\d{4}-\d{2}-\d{2})", text)
    if m:
        return m.group(1), m.group(2)
    try:
        version = (root / "VERSION.txt").read_text(encoding="utf-8").strip()
    except OSError:
        version = "0.0.0"
    return version, date.today().isoformat()


def strip_missing_images(text: str, md_path: Path) -> tuple[str, int]:
    """把本地图片改成绝对 file URI，缺失的图片行直接移除，避免生成破图。"""
    out = []
    dropped = 0
    for line in text.splitlines():
        m = re.match(r"^!\[([^\]]*)\]\(([^)]+)\)\s*$", line)
        if not m:
            out.append(line)
            continue
        alt, ref = m.group(1), m.group(2)
        if ref.startswith(("http://", "https://", "file://")):
            out.append(line)
            continue
        path = (md_path.parent / ref).resolve()
        if not path.exists():
            dropped += 1
            continue
        out.append(f"![{alt}]({path.as_uri()})")
    return "\n".join(out) + "\n", dropped


def main() -> None:
    root = Path(__file__).resolve().parents[2]
    md_path = Path(sys.argv[1]) if len(sys.argv) > 1 else root / "docs" / "Mote-用户手册.md"
    out_path = Path(sys.argv[2]) if len(sys.argv) > 2 else root / "dist" / "Mote-用户手册.pdf"

    if not md_path.exists():
        sys.exit(f"找不到手册源文件：{md_path}")
    pandoc = shutil.which("pandoc")
    if not pandoc:
        sys.exit("缺少 pandoc：brew install pandoc")
    try:
        from weasyprint import HTML
    except ImportError:
        sys.exit("缺少 WeasyPrint：python3 -m pip install weasyprint（macOS 另需 brew install pango）")

    version, date_text = read_meta(md_path, root)
    body, dropped = strip_missing_images(md_path.read_text(encoding="utf-8"), md_path)
    out_path.parent.mkdir(parents=True, exist_ok=True)

    print(f"📖  Markdown : {md_path}")
    print(f"🏷️   Version  : v{version}（{date_text}）")
    if dropped:
        print(f"⚠️   跳过缺失截图：{dropped} 张")

    with tempfile.TemporaryDirectory(prefix="mote-manual-") as tmp:
        tmp_dir = Path(tmp)
        body_md = tmp_dir / "body.md"
        body_md.write_text(body, encoding="utf-8")
        css_path = tmp_dir / "manual.css"
        css_path.write_text(CSS_TEMPLATE.substitute(version=version), encoding="utf-8")
        cover_path = tmp_dir / "cover.html"
        cover_path.write_text(
            COVER_TEMPLATE.substitute(version=version, date=date_text), encoding="utf-8"
        )
        html_path = tmp_dir / "manual.html"

        print("🖨️   pandoc 生成 HTML...")
        subprocess.run(
            [
                pandoc, str(body_md), "-f", "gfm+implicit_figures", "-t", "html5",
                "--standalone", "--metadata", f"title=Mote 用户手册 v{version}",
                "--css", str(css_path), "--include-before-body", str(cover_path),
                "-o", str(html_path),
            ],
            check=True,
        )
        print("🖨️   WeasyPrint 生成 PDF...")
        HTML(filename=str(html_path)).write_pdf(str(out_path))

    print(f"✅  Done! {out_path}（{out_path.stat().st_size:,} 字节）")


if __name__ == "__main__":
    main()
