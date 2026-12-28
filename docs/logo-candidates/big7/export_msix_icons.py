# -*- coding: utf-8 -*-
"""Export MSIX icon assets for the selected main logo (B03 Zipper W7z).

Source of truth : docs/logo-candidates/big7/03-zipper-w7z.svg (used as-is, never modified)
Output          : src/7zip.WinUI.Package/Assets/  (replaces the placeholder assets)

What is generated (all PNGs are transparent RGBA, rendered from the vector SVG):
  base assets referenced by Package.appxmanifest / the .wapproj:
    StoreLogo.png           50x50
    Square44x44Logo.png     44x44
    Square150x150Logo.png   150x150
    Wide310x150Logo.png     310x150
    7zip.ico                16,20,24,32,40,48,64,128,256 (PNG-compressed frames)
  scale variants (scale-125/150/200/400; the base file is the 100% one):
    StoreLogo.scale-*.png, Square44x44Logo.scale-*.png,
    Square150x150Logo.scale-*.png, Wide310x150Logo.scale-*.png
  taskbar / start list variants:
    Square44x44Logo.targetsize-{16,24,32,48,256}.png
    Square44x44Logo.targetsize-{16,24,32,48,256}_altform-unplated.png

Framing: the 512 canvas of the SVG is re-framed per asset — the glyph bounding box
(alpha bbox incl. drop shadows) is centred and scaled to fill 80% of the square
(or 80% of the wide tile's height). The source SVG is not changed.

Requires: Google Chrome or Microsoft Edge (headless) + Pillow.
"""
import io
import os
import shutil
import struct
import subprocess
import sys
import tempfile

from PIL import Image

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
SRC_SVG = os.path.join(REPO, "docs", "logo-candidates", "big7", "03-zipper-w7z.svg")
OUT_DIR = os.path.join(REPO, "src", "7zip.WinUI.Package", "Assets")
VIEW = 512.0          # SVG viewBox size
FILL = 0.80           # content fills 80% of the icon's framing box (10% padding each side)

CHROME_CANDIDATES = [
    r"C:\Program Files\Google\Chrome\Application\chrome.exe",
    r"C:\Program Files (x86)\Google\Chrome\Application\chrome.exe",
    r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
]


def find_browser():
    for p in CHROME_CANDIDATES:
        if os.path.isfile(p):
            return p
    for name in ("chrome", "google-chrome", "chromium", "msedge", "microsoft-edge"):
        p = shutil.which(name)
        if p:
            return p
    raise SystemExit("No Chrome/Edge found for headless rendering")


BROWSER = find_browser()


def make_svg_with_viewbox(src_text, viewbox):
    """Rewrite the root <svg> element to use the given viewBox and fill its viewport."""
    end = src_text.index(">")
    open_tag = src_text[: end + 1]
    rest = src_text[end + 1 :]
    assert open_tag.startswith("<svg")
    new_tag = (
        '<svg xmlns="http://www.w3.org/2000/svg" '
        f'viewBox="{viewbox[0]:.3f} {viewbox[1]:.3f} {viewbox[2]:.3f} {viewbox[3]:.3f}" '
        'width="100%" height="100%" preserveAspectRatio="xMidYMid meet" '
        'role="img" aria-labelledby="tb03">'
    )
    return new_tag + rest


def write_html(path, img_src):
    html = (
        '<!DOCTYPE html><html><head><meta charset="utf-8"><style>'
        "html,body{margin:0;padding:0;width:100%;height:100%;background:transparent;overflow:hidden}"
        "img{display:block;width:100vw;height:100vh}"
        "</style></head><body>"
        f'<img src="{img_src}">'
        "</body></html>"
    )
    with open(path, "w", encoding="utf-8") as f:
        f.write(html)


def render(url, width, height, out_png):
    profile = tempfile.mkdtemp(prefix="icon-render-")
    try:
        cmd = [
            BROWSER,
            "--headless=new",
            "--disable-gpu",
            "--hide-scrollbars",
            "--no-first-run",
            "--disable-extensions",
            "--default-background-color=00000000",
            "--force-device-scale-factor=1",
            f"--user-data-dir={profile}",
            f"--window-size={width},{height}",
            f"--screenshot={out_png}",
            url,
        ]
        res = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120)
        if res.returncode != 0 or not os.path.isfile(out_png):
            raise RuntimeError(f"render failed ({res.returncode}) for {width}x{height}")
    finally:
        shutil.rmtree(profile, ignore_errors=True)
    img = Image.open(out_png)
    img.load()
    return img


def downscale_premultiplied(img, w, h):
    """High-quality resize without dark fringes (premultiply -> resize -> unpremultiply)."""
    img = img.convert("RGBA")
    r, g, b, a = img.split()
    zero = Image.new("L", img.size, 0)
    # premultiply: channel = channel * alpha / 255
    pm = [Image.composite(c, zero, a).resize((w, h), Image.LANCZOS) for c in (r, g, b)]
    alpha = a.resize((w, h), Image.LANCZOS)
    res = Image.new("RGBA", (w, h))
    px_pm = [c.load() for c in pm]
    px_a = alpha.load()
    px_out = res.load()
    for y in range(h):
        for x in range(w):
            av = px_a[x, y]
            if av == 0:
                px_out[x, y] = (0, 0, 0, 0)
            else:
                px_out[x, y] = (
                    min(255, round(px_pm[0][x, y] * 255 / av)),
                    min(255, round(px_pm[1][x, y] * 255 / av)),
                    min(255, round(px_pm[2][x, y] * 255 / av)),
                    av,
                )
    return res


def px(v):
    """Round half up (62.5 -> 63), matching the MSIX recommended asset sizes."""
    return int(v + 0.5)


class Renderer:
    """Renders two high-resolution masters once, then derives every asset size from them.

    Note: headless Chrome enforces a minimum window size (~500px), so we never ask it for
    small screenshots; all small sizes are produced by premultiplied Lanczos downscaling.
    """

    SQ_MASTER = 1024
    WIDE_MASTER = (1240, 600)

    def __init__(self, work, square_svg_url, wide_svg_url):
        self.work = work
        self.html_square = os.path.join(work, "square.html")
        self.html_wide = os.path.join(work, "wide.html")
        write_html(self.html_square, square_svg_url)
        write_html(self.html_wide, wide_svg_url)
        self.url_square = "file:///" + self.html_square.replace("\\", "/")
        self.url_wide = "file:///" + self.html_wide.replace("\\", "/")
        self.masters = {}

    def master(self, wide):
        if wide not in self.masters:
            if wide:
                w, h = self.WIDE_MASTER
                url = self.url_wide
                raw = os.path.join(self.work, f"master_wide_{w}x{h}.png")
            else:
                w = h = self.SQ_MASTER
                url = self.url_square
                raw = os.path.join(self.work, f"master_square_{w}x{h}.png")
            img = render(url, w, h, raw).convert("RGBA")
            if img.size != (w, h):
                raise RuntimeError(f"unexpected render size {img.size} for {w}x{h}")
            self.masters[wide] = img
        return self.masters[wide]

    def get(self, wide, w, h):
        m = self.master(wide)
        if m.size == (w, h):
            return m
        return downscale_premultiplied(m, w, h)


def write_png(img, path):
    img.save(path, format="PNG", optimize=True)


def write_ico(frames, path):
    """Write a multi-resolution .ico using PNG-compressed frames (Vista+)."""
    blobs = []
    for size, img in frames:
        buf = io.BytesIO()
        img.save(buf, format="PNG", optimize=True)
        blobs.append((size, buf.getvalue()))
    n = len(blobs)
    header = struct.pack("<HHH", 0, 1, n)
    offset = 6 + 16 * n
    entries = b""
    for size, data in blobs:
        w = size if size < 256 else 0
        entries += struct.pack("<BBBBHHII", w, w, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    with open(path, "wb") as f:
        f.write(header + entries + b"".join(d for _, d in blobs))


def main():
    with open(SRC_SVG, "r", encoding="utf-8") as f:
        src = f.read()

    work = tempfile.mkdtemp(prefix="msix-icons-")
    try:
        # 1) measure the content bbox (alpha bbox of a 1024px transparent render incl. shadows)
        probe_svg = os.path.join(work, "probe.svg")
        with open(probe_svg, "w", encoding="utf-8") as f:
            f.write(src)
        probe_html = os.path.join(work, "probe.html")
        write_html(probe_html, "file:///" + probe_svg.replace("\\", "/"))
        probe = render("file:///" + probe_html.replace("\\", "/"), 1024, 1024, os.path.join(work, "probe.png"))
        alpha = probe.convert("RGBA").getchannel("A")
        # ignore very faint shadow tails
        mask = alpha.point(lambda v: 255 if v > 8 else 0)
        bx0, by0, bx1, by1 = mask.getbbox()
        k = VIEW / 1024.0
        cx0, cy0, cx1, cy1 = bx0 * k, by0 * k, bx1 * k, by1 * k
        cw, ch = cx1 - cx0, cy1 - cy0
        ccx, ccy = (cx0 + cx1) / 2.0, (cy0 + cy1) / 2.0
        print(f"content bbox (viewBox units): x {cx0:.2f}..{cx1:.2f}  y {cy0:.2f}..{cy1:.2f}  ({cw:.1f} x {ch:.1f})")
        print(f"content centre: ({ccx:.2f}, {ccy:.2f})")

        # 2) framing boxes
        side = max(cw, ch) / FILL
        square_vb = (ccx - side / 2.0, ccy - side / 2.0, side, side)
        wide_aspect = 310.0 / 150.0
        wide_h = max(ch / FILL, cw / (FILL * wide_aspect))
        wide_w = wide_h * wide_aspect
        wide_vb = (ccx - wide_w / 2.0, ccy - wide_h / 2.0, wide_w, wide_h)
        print(f"square crop: {square_vb[0]:.2f},{square_vb[1]:.2f} size {side:.2f}")
        print(f"wide crop  : {wide_vb[0]:.2f},{wide_vb[1]:.2f} size {wide_w:.2f} x {wide_h:.2f}")

        square_svg = os.path.join(work, "square.svg")
        wide_svg = os.path.join(work, "wide.svg")
        with open(square_svg, "w", encoding="utf-8") as f:
            f.write(make_svg_with_viewbox(src, square_vb))
        with open(wide_svg, "w", encoding="utf-8") as f:
            f.write(make_svg_with_viewbox(src, wide_vb))

        rnd = Renderer(
            work,
            "file:///" + square_svg.replace("\\", "/"),
            "file:///" + wide_svg.replace("\\", "/"),
        )

        os.makedirs(OUT_DIR, exist_ok=True)
        written = []

        def emit(name, wide, w, h):
            img = rnd.get(wide, w, h)
            write_png(img, os.path.join(OUT_DIR, name))
            written.append((name, w, h))

        # 3) base assets (also the 100% scale)
        emit("StoreLogo.png", False, 50, 50)
        emit("Square44x44Logo.png", False, 44, 44)
        emit("Square150x150Logo.png", False, 150, 150)
        emit("Wide310x150Logo.png", True, 310, 150)

        # 4) scale variants
        for name, w, h in [
            ("StoreLogo", 50, 50),
            ("Square44x44Logo", 44, 44),
            ("Square150x150Logo", 150, 150),
        ]:
            for sfx, f in [("scale-125", 1.25), ("scale-150", 1.5), ("scale-200", 2.0), ("scale-400", 4.0)]:
                emit(f"{name}.{sfx}.png", False, px(w * f), px(h * f))
        for sfx, f in [("scale-125", 1.25), ("scale-150", 1.5), ("scale-200", 2.0), ("scale-400", 4.0)]:
            emit(f"Wide310x150Logo.{sfx}.png", True, px(310 * f), px(150 * f))

        # 5) taskbar / start list variants
        for s in (16, 24, 32, 48, 256):
            emit(f"Square44x44Logo.targetsize-{s}.png", False, s, s)
            emit(f"Square44x44Logo.targetsize-{s}_altform-unplated.png", False, s, s)

        # 6) 7zip.ico (multi-resolution, PNG frames)
        ico_sizes = (16, 20, 24, 32, 40, 48, 64, 128, 256)
        frames = [(s, rnd.get(False, s, s)) for s in ico_sizes]
        write_ico(frames, os.path.join(OUT_DIR, "7zip.ico"))
        written.append(("7zip.ico", 0, 0))

        print(f"\nwrote {len(written)} files to {OUT_DIR}")
        for name, w, h in written:
            print(f"  {name:<58} {w}x{h}" if w else f"  {name:<58} sizes {ico_sizes}")
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main()
