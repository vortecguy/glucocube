#!/usr/bin/env python3
"""Draws the documentation graphics and the flyer with headless Chrome.

Every screen in them is a preview drawn by the firmware's own code, so run the previews first:

    make -C test/host preview && python3 tools/doc_images.py

Writes docs/img/nm-tv.png, touch-gestures.png, graph-scale.png, usb-flash.png and flyer.png,
plus docs/flyer.pdf. The flyer's source is docs/flyer.html.
"""
import pathlib
import subprocess

ROOT = pathlib.Path(__file__).resolve().parent.parent
SCREENS = ROOT / "docs" / "screens"
IMG = ROOT / "docs" / "img"
WORK = ROOT / "test" / "host" / "build" / "doc"
CHROME = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"

CSS = """
* { box-sizing: border-box; }
html, body { margin: 0; background: #fff; }
body { font-family: -apple-system, "Segoe UI", Roboto, system-ui, sans-serif; color: #14202a;
       -webkit-print-color-adjust: exact; print-color-adjust: exact; }
h1, h2, h3, b.t { font-family: ui-rounded, "SF Pro Rounded", -apple-system, system-ui, sans-serif; }
.scr { display: block; image-rendering: pixelated; border-radius: 3px; background: #000; }

/* NM-TV-154: white case, LEDs above and below the screen, touch spot on top. */
.nmtv { position: relative; display: inline-grid; justify-items: center; padding-top: var(--top); }
.nmtv .lid { position: absolute; top: 0; left: 6%; right: 6%; height: var(--top); border-radius: 10px 10px 0 0;
             background: linear-gradient(180deg, #e9edef, #d4dade); }
.nmtv .touch { position: absolute; top: calc(var(--top) * .22); left: 50%; transform: translateX(-50%);
               width: calc(var(--w) * .2); height: calc(var(--top) * .5); border-radius: 99px;
               background: #b9c3c9; box-shadow: inset 0 1px 2px rgba(0,0,0,.25); }
.nmtv .body { width: var(--w); padding: calc(var(--w) * .085) calc(var(--w) * .1) calc(var(--w) * .11);
              background: linear-gradient(165deg, #ffffff, #eef2f4 60%, #dfe5e8); border-radius: calc(var(--w) * .07);
              box-shadow: 0 18px 34px rgba(10,20,25,.22), inset 0 1px 0 #fff, inset 0 -3px 6px rgba(0,0,0,.06);
              display: grid; justify-items: center; gap: calc(var(--w) * .035); }
.nmtv .leds { display: flex; gap: calc(var(--w) * .05); }
.nmtv .leds i { width: calc(var(--w) * .03); height: calc(var(--w) * .03); border-radius: 50%;
                background: #fffbe8; box-shadow: 0 0 6px 2px rgba(255,230,140,.8); }
.nmtv .leds i.y { background: #ffe066; box-shadow: 0 0 6px 2px rgba(255,200,40,.85); }
.nmtv .bezel { background: #0b0d0f; padding: calc(var(--w) * .035); border-radius: calc(var(--w) * .03); }
.nmtv .bezel img { width: calc(var(--w) * .73); height: calc(var(--w) * .73); }

/* Smart Weather Clock: dark cube. */
.clock { display: inline-grid; place-items: center; width: var(--w); height: var(--w); border-radius: 7%;
         background: linear-gradient(160deg, #2c3035, #1b1d20 45%, #0e0f11); box-shadow: 0 18px 34px rgba(10,20,25,.25); }
.clock img { width: 72%; height: 72%; }

.callout { font-size: 15px; line-height: 1.35; color: #52616b; }
.callout b { color: #14202a; }
"""


def nmtv(screen, w=260):
    top = max(10, w // 18)
    return (f'<div class="nmtv" style="--w:{w}px;--top:{top}px"><div class="lid"></div><div class="touch"></div>'
            f'<div class="body"><div class="leds"><i></i><i></i></div>'
            f'<div class="bezel"><img class="scr" src="{SCREENS / screen}.png" alt=""></div>'
            f'<div class="leds"><i></i><i class="y"></i><i class="y"></i></div></div></div>')


def clock(screen, w=220):
    return f'<div class="clock" style="--w:{w}px"><img class="scr" src="{SCREENS / screen}.png" alt=""></div>'


def page(body, extra_css=""):
    return f"<!doctype html><html><head><meta charset='utf-8'><style>{CSS}{extra_css}</style></head><body>{body}</body></html>"


def shot(name, html, w, h):
    WORK.mkdir(parents=True, exist_ok=True)
    src = WORK / f"{name}.html"
    src.write_text(html)
    out = IMG / f"{name}.png"
    subprocess.run([CHROME, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=2",
                    f"--window-size={w},{h}", f"--screenshot={out}", "--allow-file-access-from-files",
                    "--default-background-color=FFFFFFFF", src.as_uri()],
                   check=True, capture_output=True)
    print(f"wrote {out.relative_to(ROOT)}")


def device_picture():
    body = f"""<div style="padding:30px 20px;display:grid;justify-items:start;gap:14px">
      <div style="position:relative">{nmtv('20-gluroo-meal', 300)}
        <div class="callout" style="position:absolute;left:336px;top:-6px;width:220px"><b>Touch spot</b> on top of the case: tap or hold</div>
        <svg style="position:absolute;left:186px;top:2px" width="150" height="20"><path d="M2 12 H140" stroke="#2f9e6e" stroke-width="2.5" fill="none"/><circle cx="4" cy="12" r="4" fill="#2f9e6e"/></svg>
        <div class="callout" style="position:absolute;left:336px;top:50px;width:220px"><b>LEDs</b> above and below the screen are wired to power and stay on</div>
        <div class="callout" style="position:absolute;left:336px;top:300px;width:220px"><b>USB-C</b>: power, and data for the first install</div>
      </div></div>"""
    shot("nm-tv", page(body), 620, 430)


def gestures():
    arrow = ('<svg width="120" height="70" viewBox="0 0 120 70"><path d="M8 26 H108 M96 14 L110 26 L96 38" stroke="#3f86c4" '
             'stroke-width="3" fill="none" stroke-linecap="round" stroke-linejoin="round"/><path d="M112 48 H12 M24 36 L10 48 L24 60" '
             'stroke="#3f86c4" stroke-width="3" fill="none" stroke-linecap="round" stroke-linejoin="round"/></svg>')
    def label(t, s):
        return f'<div style="text-align:center;display:grid;gap:3px"><b class="t" style="font-size:19px">{t}</b><span class="callout">{s}</span></div>'
    def col(screen, t, s):
        return f'<div style="display:grid;justify-items:center;gap:12px">{nmtv(screen, 230)}{label(t, s)}</div>'
    def link(t, s):
        return f'<div style="display:grid;justify-items:center;gap:4px;padding-bottom:80px"><b class="t" style="font-size:18px;color:#3f86c4">{t}</b>{arrow}<span class="callout">{s}</span></div>'
    body = f"""<div style="padding:30px 34px;display:flex;align-items:center;justify-content:center;gap:10px">
      {col('08-large-view', 'Large view', 'Readable across the room')}
      {link('Tap', 'switches back and forth')}
      {col('20-gluroo-meal', 'Normal view', 'Value, carbs | IOB, 3-hour graph')}
      {link('Hold 2 s', 'switches back and forth')}
      {col('29-large-onboard', 'Carbs and IOB', 'Big value, arrow, active carbs and IOB')}
    </div>"""
    shot("touch-gestures", page(body), 1060, 420)


def graph_scale():
    def panel(screen, title, notes):
        items = "".join(f"<li>{n}</li>" for n in notes)
        return f"""<div style="display:grid;grid-template-columns:auto 1fr;gap:22px;align-items:center">
          <img class="scr" style="width:300px;height:300px" src="{SCREENS / screen}.png" alt="">
          <div style="display:grid;gap:8px"><b class="t" style="font-size:20px">{title}</b>
          <ul class="callout" style="margin:0;padding-left:18px;display:grid;gap:6px">{items}</ul></div></div>"""
    body = f"""<div style="padding:28px 34px;display:grid;gap:18px">
      <div style="display:grid;gap:4px"><b class="t" style="font-size:24px">Carbs and boluses on one scale</b>
        <span class="callout">Carb bars (pink) rise from the bottom; boluses (blue) hang from the top, drawn as the grams they cover:
        units × carb ratio. Full height is the biggest entry on screen, never less than 10 g.</span></div>
      <div style="display:grid;grid-template-columns:1fr 1fr;gap:30px">
        {panel('33-scale-small-snack', 'A small snack', ['6 g of grapes: the scale stays at 10 g, so it still shows', '0.8 u × 5 g/u covers 4 g: the blue bar is a little shorter'])}
        {panel('34-scale-60g-meal', 'A 60 g meal', ['12 u × 5 g/u = 60 g: both bars the same height, covered', '15 g apple with 1.5 u (7.5 g): blue bar half as tall, under-bolused'])}
      </div></div>"""
    shot("graph-scale", page(body), 1060, 470)


def usb_flash():
    def step(n, t, s):
        return (f'<div style="display:grid;gap:6px;align-content:start;padding:14px 16px;border:1px solid #d5dee3;border-radius:12px;background:#fff">'
                f'<span style="width:30px;height:30px;border-radius:50%;background:#2f9e6e;color:#fff;display:grid;place-items:center;font-weight:700">{n}</span>'
                f'<b class="t" style="font-size:17px">{t}</b><span class="callout" style="font-size:14px">{s}</span></div>')
    body = f"""<div style="padding:24px 28px;background:#f1f6f4;display:grid;grid-template-columns:repeat(5,1fr);gap:12px">
      {step(1, 'Plug in', 'USB-C data cable from the NM-TV to a computer')}
      {step(2, 'Open the flasher', 'Espressif ESP Tool in Chrome or Edge, speed 115200')}
      {step(3, 'Erase, then flash', 'glucocube-nm-tv-&lt;version&gt;.bin at address 0x0')}
      {step(4, 'Set it up', 'Join GlucoCube-Setup on a phone; enter WiFi and your data source')}
      {step(5, 'Later updates', 'Over WiFi from its own update page, with the -update.bin')}
    </div>"""
    shot("usb-flash", page(body), 1060, 210)


def flyer():
    src = ROOT / "docs" / "flyer.html"
    WORK.mkdir(parents=True, exist_ok=True)
    # The flyer uses relative paths (screens/, img/) so it also works from the repo; render it in place.
    subprocess.run([CHROME, "--headless=new", "--disable-gpu", "--no-pdf-header-footer", "--allow-file-access-from-files",
                    f"--print-to-pdf={ROOT / 'docs' / 'flyer.pdf'}", src.as_uri()], check=True, capture_output=True)
    print("wrote docs/flyer.pdf")
    subprocess.run([CHROME, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=2",
                    "--window-size=816,1056", f"--screenshot={IMG / 'flyer.png'}", "--allow-file-access-from-files",
                    src.as_uri()], check=True, capture_output=True)
    print("wrote docs/img/flyer.png")


if __name__ == "__main__":
    device_picture()
    gestures()
    graph_scale()
    usb_flash()
    flyer()
