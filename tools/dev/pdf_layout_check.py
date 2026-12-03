#!/usr/bin/env python3
"""比对两份 Markdown 导出的 PDF 是否版式一致。

用法：
    python3 tools/dev/pdf_layout_check.py baseline.pdf candidate.pdf

检查项：
  - 页数与每页纸张尺寸（A4 应为 595.28 x 841.89）
  - 每页正文/图片包围盒，换算左右上下页边距
  - 正文字体与字号（按字符数统计）
  - 每页 110 dpi 渲染结果是否逐像素一致

依赖 PyMuPDF：python3 -m pip install pymupdf
"""

from __future__ import annotations

import argparse
import sys

try:
    import pymupdf
except ImportError:  # pragma: no cover - 运行环境缺少依赖时的友好提示
    print("需要 PyMuPDF：python3 -m pip install pymupdf", file=sys.stderr)
    raise SystemExit(2)


def page_metrics(page: "pymupdf.Page") -> dict:
    rects = [
        pymupdf.Rect(block["bbox"])
        for block in page.get_text("dict")["blocks"]
        if block["type"] == 0
    ]
    for image in page.get_images(full=True):
        rects.extend(page.get_image_rects(image[0]))
    if not rects:
        bbox = pymupdf.Rect(0, 0, 0, 0)
    else:
        bbox = rects[0]
        for rect in rects[1:]:
            bbox |= rect

    fonts: dict[tuple[str, float], int] = {}
    for block in page.get_text("dict")["blocks"]:
        if block["type"] != 0:
            continue
        for line in block["lines"]:
            for span in line["spans"]:
                key = (span["font"], round(float(span["size"]), 2))
                fonts[key] = fonts.get(key, 0) + len(span["text"])

    return {
        "width": page.rect.width,
        "height": page.rect.height,
        "margins": (
            bbox.x0,
            bbox.y0,
            page.rect.x1 - bbox.x1,
            page.rect.y1 - bbox.y1,
        ),
        "fonts": fonts,
    }


def compare(baseline_path: str, candidate_path: str, dpi: int, tolerance: float) -> bool:
    baseline = pymupdf.open(baseline_path)
    candidate = pymupdf.open(candidate_path)
    ok = True

    print(f"baseline : {baseline_path} ({baseline.page_count} pages)")
    print(f"candidate: {candidate_path} ({candidate.page_count} pages)")
    if baseline.page_count != candidate.page_count:
        print(f"FAIL 页数不同：{baseline.page_count} != {candidate.page_count}")
        ok = False

    for index in range(min(baseline.page_count, candidate.page_count)):
        left = page_metrics(baseline[index])
        right = page_metrics(candidate[index])
        page_no = index + 1

        for key in ("width", "height"):
            if abs(left[key] - right[key]) > tolerance:
                print(f"FAIL 第 {page_no} 页 {key}：{left[key]:.2f} != {right[key]:.2f}")
                ok = False

        names = ("左", "上", "右", "下")
        for name, a, b in zip(names, left["margins"], right["margins"]):
            if abs(a - b) > tolerance:
                print(f"FAIL 第 {page_no} 页{name}边距：{a:.2f} != {b:.2f}")
                ok = False

        if left["fonts"] != right["fonts"]:
            only_left = sorted(set(left["fonts"]) - set(right["fonts"]))
            only_right = sorted(set(right["fonts"]) - set(left["fonts"]))
            print(f"FAIL 第 {page_no} 页字体/字号不同")
            if only_left:
                print(f"     基线独有：{only_left}")
            if only_right:
                print(f"     候选独有：{only_right}")
            ok = False

        pix_left = baseline[index].get_pixmap(dpi=dpi)
        pix_right = candidate[index].get_pixmap(dpi=dpi)
        if pix_left.samples != pix_right.samples:
            print(f"FAIL 第 {page_no} 页 {dpi} dpi 渲染不一致")
            ok = False

        if ok:
            print(
                f"PASS 第 {page_no} 页：{left['width']:.2f}x{left['height']:.2f}pt，"
                f"边距 左{left['margins'][0]:.2f}/上{left['margins'][1]:.2f}/"
                f"右{left['margins'][2]:.2f}/下{left['margins'][3]:.2f}，"
                f"字体 {len(left['fonts'])} 种，渲染一致"
            )

    print("RESULT:", "PASS" if ok else "FAIL")
    return ok


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", help="旧壳导出的基线 PDF")
    parser.add_argument("candidate", help="待验收的 PDF")
    parser.add_argument("--dpi", type=int, default=110, help="渲染比对 DPI，默认 110")
    parser.add_argument(
        "--tolerance", type=float, default=0.01, help="尺寸/边距容差（pt），默认 0.01"
    )
    args = parser.parse_args()
    return 0 if compare(args.baseline, args.candidate, args.dpi, args.tolerance) else 1


if __name__ == "__main__":
    raise SystemExit(main())
