"""Your own picture for the Vita's bubble, LiveArea or 4:3 border, made to the size and kind the Vita takes.

usage: my_art.py SRC OUT WIDTH HEIGHT [png8] [fit] [zoom=Z] [center=X,Y]
    SRC: any picture Pillow reads (PNG, JPG, WebP...), of any size: scaled to cover WIDTH by HEIGHT and cut to it
         from the middle, so nothing is stretched
    png8: written as an 8-bit (256-colour) PNG, which the Vita's bubble and LiveArea need; else as full colour
    fit: the whole picture shown, nothing cut: scaled to fit inside, the room left filled with a blurred, darker
         copy of it
    zoom=Z: only the middle 1/Z of the picture used first (zoom=1.5: closer in), around center=X,Y (from 0,0 the top
         left to 1,1 the bottom right; 0.5,0.5 by default): my_art/zoom.txt gives them for each picture
Small pictures (the bubble, the Start button) are sharpened a little after they are scaled down, as the Vita shows
them at their own size.

The build (CMakeLists.txt's cvs2_art) runs it for each file in ports/my_art/ named as the one it stands for:
icon0.png, bg.png, startup.png or border.png, or with _fit (bg_fit.png) for the whole picture uncut.
"""
import sys

try:
    from PIL import Image, ImageOps, ImageFilter, ImageEnhance
except ImportError:
    sys.exit("my_art: Pillow is needed for your own art (sudo apt install python3-pil)")


def main():
    src, out, w, h = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
    png8 = "png8" in sys.argv[5:]
    fit = "fit" in sys.argv[5:]
    im = Image.open(src)
    im = ImageOps.exif_transpose(im)
    if im.mode in ("RGBA", "LA", "P"):
        im = im.convert("RGBA")
        ground = Image.new("RGBA", im.size, (0, 0, 0, 255))
        im = Image.alpha_composite(ground, im)
    im = im.convert("RGB")
    opts = dict(a.split("=", 1) for a in sys.argv[5:] if "=" in a)
    zoom = max(1.0, float(opts.get("zoom", "1")))
    cx, cy = (float(v) for v in opts.get("center", "0.5,0.5").split(","))
    if zoom > 1.0:
        cw, ch = im.width / zoom, im.height / zoom
        x0 = min(max(cx * im.width - cw / 2, 0), im.width - cw)
        y0 = min(max(cy * im.height - ch / 2, 0), im.height - ch)
        im = im.crop((round(x0), round(y0), round(x0 + cw), round(y0 + ch)))
    elif "center" in opts and not fit:
        # no zoom: the cut to the size's shape taken around the centre given
        im = ImageOps.fit(im, (w, h), Image.LANCZOS, centering=(cx, cy))
    if fit:
        ground = ImageOps.fit(im, (w, h), Image.LANCZOS).filter(ImageFilter.GaussianBlur(max(w, h) / 40))
        ground = ImageEnhance.Brightness(ground).enhance(0.6)
        whole = ImageOps.contain(im, (w, h), Image.LANCZOS)
        ground.paste(whole, ((w - whole.width) // 2, (h - whole.height) // 2))
        im = ground
    elif im.size != (w, h):
        im = ImageOps.fit(im, (w, h), Image.LANCZOS, centering=(cx, cy))
    if w <= 300:
        im = im.filter(ImageFilter.UnsharpMask(radius=1.2, percent=70, threshold=2))
    if png8:
        im = im.quantize(colors=256, method=Image.MEDIANCUT, dither=Image.FLOYDSTEINBERG)
    im.save(out, "PNG", optimize=True)
    print(f"my_art: {src} as {out}, {w}x{h}{' 8-bit' if png8 else ''}{', whole' if fit else ''}"
          f"{f', zoom {zoom:g} at {cx:g},{cy:g}' if zoom > 1 else ''}")


if __name__ == "__main__":
    main()
