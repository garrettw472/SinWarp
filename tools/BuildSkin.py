"""Build SinWarp native MPC TUI and a desktop overview preview from one layout."""
import argparse
import json
import math
import sys
import struct
from xml.etree import ElementTree as ET
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

parser = argparse.ArgumentParser()
for name in ("sdk", "params", "skin", "preview"):
    parser.add_argument(name, type=Path)
args = parser.parse_args()
sys.path.insert(0, str(args.sdk / "tools"))
import gen_ui as g

params = g.load_params(str(args.params))
metadata = json.loads(args.params.read_text(encoding="utf-8"))
raw_params = metadata["params"]
by_id = {raw["id"]: param for raw, param in zip(raw_params, params)}
skin = args.skin
skin.mkdir(parents=True, exist_ok=True)
args.preview.parent.mkdir(parents=True, exist_ok=True)

INK = "ff171719"
PAPER = "fff7f6f3"
MUTED = "ff535359"
WHITE = "ffffffff"
CENTER = "horizontallyCentred verticallyCentred"
TRANSPARENT = "00000000"
canvas = (1280, 628)

def rect(bounds):
    return " ".join(map(str, bounds))

def color(value):
    return "#" + value[2:]

def font(size, bold=False):
    for name in (("arialbd.ttf", "DejaVuSans-Bold.ttf") if bold else ("arial.ttf", "DejaVuSans.ttf")):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()

def label(name, bounds, value, size=24, ink=INK, align="left", kind="Text"):
    return g.entry(name, "Label", g.label_data(kind, ink, size, align, value),
                   rect(bounds), "No", "Show", "Always")

def bound(name, kind, data, bounds, param):
    return g.entry(name, kind, data, rect(bounds), "Yes", "Hide", "Always",
                   remap=[("Data", param.handle)])

def button_face(draw, size, active):
    width, height = size
    draw.rounded_rectangle((0, 0, width - 1, height - 1), 7, fill="#343434", outline="#181818")
    draw.rounded_rectangle((2, 2, width - 3, height - 4), 5,
                           fill="#454545" if active else "#b9b9b9")
    draw.rounded_rectangle((5, 5, width - 6, height - 6), 3,
                           fill="#232323" if active else "#fafafa")
    draw.line((8, 5, width - 9, 5), fill="#777777" if active else "#ffffff", width=2)
    draw.line((8, height - 6, width - 9, height - 6),
              fill="#171717" if active else "#d1d1d1", width=2)

def button_image(text, size, active):
    key = text.lower().replace(" ", "-")
    path = f"button-{key}-{size[0]}x{size[1]}-{'on' if active else 'off'}.png"
    if (skin / path).exists():
        return path
    image = Image.new("RGBA", size)
    draw = ImageDraw.Draw(image)
    button_face(draw, size, active)
    draw.text((size[0] / 2, size[1] / 2), text, font=font(23, True),
              fill=color(WHITE if active else INK), anchor="mm")
    image.save(skin / path)
    return path

DIAL_FRAME = 64
SMALL_DIAL_FRAME = 46

def knob_strip():
    # Draw at 2x and downsample each frame for crisp ridges and pointer edges.
    size, center = DIAL_FRAME * 2, DIAL_FRAME
    face = Image.new("RGBA", (size, size))
    draw = ImageDraw.Draw(face)
    def ring(radius, fill, outline=None, width=1, dy=0):
        draw.ellipse((center-radius, center-radius+dy, center+radius, center+radius+dy),
                     fill=fill, outline=outline, width=width)
    def point(radius, angle):
        return (center + radius * math.cos(angle), center + radius * math.sin(angle))
    ring(56, "#00000036", dy=4)
    ring(56, "#5a5a5a", "#232323", 2)
    ring(53, "#b7b7b7", "#dddddd", 2)
    for ridge in range(64):
        angle = math.tau * ridge / 64
        draw.line((point(46, angle), point(54, angle)), fill="#686868", width=2)
        shine = angle + 0.023
        draw.line((point(46, shine), point(53, shine)), fill="#dedede")
    ring(46, "#343434", "#353535", 2)
    ring(43, "#dedede")
    ring(40, "#fafafa")
    strip = Image.new("RGBA", (DIAL_FRAME, DIAL_FRAME * 101))
    for frame in range(101):
        image = face.copy()
        draw = ImageDraw.Draw(image)
        angle = math.radians(135 + 270 * frame / 100)
        draw.line((point(19, angle), point(39, angle)), fill="#171717", width=6)
        strip.paste(image.resize((DIAL_FRAME, DIAL_FRAME), Image.Resampling.LANCZOS), (0, frame * DIAL_FRAME))
    strip.save(skin / "sinwarp-knob.png")
    small = Image.new("RGBA", (SMALL_DIAL_FRAME, SMALL_DIAL_FRAME * 101))
    for frame in range(101):
        image = strip.crop((0, frame * DIAL_FRAME, DIAL_FRAME, (frame + 1) * DIAL_FRAME))
        small.paste(image.resize((SMALL_DIAL_FRAME, SMALL_DIAL_FRAME), Image.Resampling.LANCZOS),
                    (0, frame * SMALL_DIAL_FRAME))
    small.save(skin / "sinwarp-knob-small.png")

def knob_definition(wide, menu=False, caption=None, large=False, title_size=25, value_size=28):
    size = 62 if large else SMALL_DIAL_FRAME
    x = 72 if large else (67 if wide else 57)
    title_width = (266 if wide else 188) - x - 2
    value_width = (232 if wide else 159) - x - 4 if menu else title_width
    children = [
        g.entry("Dial", "Knob", g.knob_filmstrip_data("sinwarp-knob.png" if large else "sinwarp-knob-small.png", 101, "Vertical"),
                f"2 {(64 - size) // 2} {size} {size}", "No", "Show", "Always"),
        label("Parameter", (x, 0, title_width, 33), caption, title_size, INK,
              kind="Text" if caption else "Name"),
        label("Reading", (x, 31, value_width, 33), None, value_size, kind="Value"),
    ]
    if menu:
        children.append(g.entry("Menu indicator", "Image",
            g.obj(("version", 1), ("colour", WHITE), ("image", "menu-chevron.png")),
            "232 39 16 12" if wide else "159 39 16 12", "No", "Show", "Always"))
    return g.component_definition(g.control_actions("menu overlay" if menu else "knob overlay"), children, TRANSPARENT)

def button(name, parameter, index, options, bounds):
    size = bounds[2:]
    on = button_image(name, size, True)
    off = button_image(name, size, False)
    return bound(name, "Button", g.button_data(on, off, index, options), bounds, parameter)

captions = {}

def fitted_font(strings, width, preferred, bold=False):
    while preferred > 17 and any(font(preferred, bold).getlength(text) > width for text in strings):
        preferred -= 1
    return preferred

def add_knob(items, pid, bounds, wide=False, caption=None, when=None, large=False):
    param = by_id[pid]
    kind = "WideDial" if wide else "Dial"
    if param.is_discrete:
        kind += "Menu"
    caption = caption or param.name
    x = 72 if large else (67 if wide else 57)
    menu = param.is_discrete
    title_width = min(bounds[2], 266 if wide else 188) - x - 10
    value_width = min(bounds[2], (232 if wide else 159) if menu else (266 if wide else 188)) - x - 10
    title_size = fitted_font((caption,), title_width, 28 if wide else 25)
    value_size = fitted_font(param.choices or ("-000.00",), value_width, 30, bold=True)
    kind = f"{kind} {caption} {title_size}x{value_size}" + (" Large" if large else "")
    captions[kind] = (wide, menu, caption, large, title_size, value_size)
    if when:
        items.append(g.entry(param.name, kind, g.slider_data(), rect(bounds), "Yes", "Hide", "Always",
                             remap=[("Data", param.handle)], invalidating=[when] if isinstance(when, str) else when))
    else:
        items.append(bound(param.name, kind, g.slider_data(), bounds, param))

def add_buttons(items, pid, labels, x, y, width, height, gap=8):
    param = by_id[pid]
    for index, name in enumerate(labels):
        items.append(button(name, param, index, len(labels),
                            (x + index * (width + gap), y, width, height)))

def add_toggle(items, pid, name, bounds):
    param = by_id[pid]
    size = bounds[2:]
    items.append(bound(name, "Button",
                       g.button_data(button_image("On", size, True), button_image("Off", size, False), 1, 1),
                       bounds, param))

tabs = []
panels = []
maps = []
preview_pages = {}

def page(name, index, sub, items, qrows, bounds, heading=None, subtitle=None, sections=()):
    preview_pages[(index, sub)] = items
    assigned = {13 - 4 * row + column: by_id[pid].index
                for row, ids in enumerate(qrows) for column, pid in enumerate(ids) if pid}
    background = Image.new("RGB", canvas, color(PAPER))
    drawing = ImageDraw.Draw(background)
    for y, height in panels:
        if index == 0:
            drawing.rounded_rectangle((20, y, 1260, y + height), 12, fill="white", outline="#dcdbe0")
        else:
            drawing.rectangle((20, y, 1260, y + height), fill="white", outline="#171719")
            drawing.line((632, y + 1, 632, y + height - 1), fill="#b7b7bc")
    if index == 0 and sub == 0:
        logo_file = Path(__file__).resolve().parents[1] / "assets" / "SinWarp Wave Logo.png"
        with Image.open(logo_file) as source:
            logo = source.convert("RGBA")
        logo = logo.crop(logo.getchannel("A").getbbox())
        logo.thumbnail((300, 52), Image.Resampling.LANCZOS)
        background.paste(logo, (28, (66 - logo.height) // 2), logo)
        drawing.text((1240, 33), "Tap Main for Performance", font=font(18), fill=color(INK), anchor="rm")
    elif heading:
        drawing.rectangle((20, 24, 1260, 104), fill="white", outline="#171719", width=2)
        for y in range(30, 57, 4):
            drawing.line((26, y, 1254, y), fill="#66666a")
        title_font = font(25, True)
        title_width = drawing.textlength(heading, font=title_font)
        drawing.rectangle((630 - title_width / 2, 26, 650 + title_width / 2, 59), fill="white")
        drawing.text((640, 43), heading, font=title_font, fill=color(INK), anchor="mm")
        drawing.line((21, 64, 1259, 64), fill=color(INK))
        if subtitle:
            drawing.text((38, 84), subtitle, font=font(18), fill=color(INK), anchor="lm")
    for x, y, section in sections:
        drawing.text((x, y), section, font=font(21, True), fill=color(INK), anchor="lt")
    background_name = f"page-{index}-{sub}.png"
    background.save(skin / background_name)
    panels.clear()
    tabs.append(g.obj(("version", 1), ("tabName", name), ("fnKeyIndex", index), ("fnKeySubIndex", sub),
                      ("componentDefinition", g.component_definition([], items, PAPER, bg_image=background_name)),
                      ("qlinkBoundsData", bounds)))
    maps.append(g.obj(("Tab", index + 1), ("SubTab", sub + 1), ("Bank Direction", "RowTopDown"),
                      ("Q-Links", g.Obj((f"Q-Link {i}", assigned.get(i, -1)) for i in range(1, 17)))))

def panel(y, height):
    panels.append((y, height))

knob_strip()
chevron = Image.new("RGBA", (16, 12))
ImageDraw.Draw(chevron).line([(2, 3), (8, 9), (14, 3)], fill=color(MUTED), width=2)
chevron.save(skin / "menu-chevron.png")

def graph_image(filename, frames):
    return g.obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"),
                 ("image", filename), ("numFrames", frames), ("handleName", "Data"))

overview = []
overview.append(button("Sub Thru", by_id["sw_sub_thru"], 1, 1, (392, 11, 150, 44)))
add_knob(overview, "sw_sub_volume", (562, 1, 266, 64), True, "Sub Volume")
panel(67, 106)
overview.append(label("Wave", (36, 69, 156, 16), "Sine oscillator", 20))
add_buttons(overview, "sw_warp", by_id["sw_warp"].choices, 36, 112, 91, 45)
for pid, x in (("sw_warp_amt", 660), ("sw_master_mix", 850), ("sw_volume", 1050)):
    add_knob(overview, pid, (x, 91, 188, 64))

overview_columns = [
    ("comp_preset", "Compression"),
    ("sat_drive", "Saturation Drive"),
    ("clip_ceiling", "Clip Ceiling"),
    ("cutoff", "Filter Cutoff"),
]
for stage in range(1, 5):
    prefix = f"sw_s{stage}_"
    y = 195 + 99 * (stage - 1)
    panel(y, 88)
    add_toggle(overview, prefix + "enable", f"Stage {stage} bypass", (73, y + 25, 66, 38))
    for (field, caption), switch in zip(overview_columns, ("comp", "sat", "clip", "filter")):
        enabled = by_id[prefix + switch].handle
        position = by_id[prefix + switch + "_position"].handle
        for slot in range(4):
            x = 153 + slot * 270
            at_slot = f"IndexedEnabling/{slot}/4/{position}"
            add_knob(overview, prefix + field, (x, y + 12, 265, 64), True, caption,
                     (at_slot, f"IndexedEnabling/1/2/{enabled}"))
            for text, top, size in ((caption, y + 13, 25), ("OFF", y + 44, 26)):
                overview.append(g.entry(f"{caption} status", "Label",
                    g.label_data("Text", MUTED, size, "left", text),
                    rect((x + 67, top, 195, 32)), "No", "Hide", "Always",
                    invalidating=[at_slot, f"IndexedEnabling/0/2/{enabled}"]))

page("Main", 0, 0, overview,
     [tuple(f"sw_s{stage}_slot{slot}_qlink" for slot in range(1, 5)) for stage in range(1, 5)],
     [f"67 {197 + row * 99} 1169 80" for row in range(4)],
     sections=[(38, 228 + i * 99, str(i + 1)) for i in range(4)])

def lfo_prefix(number):
    return "sw_lfo" if number == 1 else f"sw_lfo{number}"

def add_lfo_rate(items, number, bounds):
    prefix = lfo_prefix(number)
    sync = by_id[prefix + "_sync"].handle
    add_knob(items, prefix + "_rate", bounds, True, "Rate (Hz)", f"IndexedEnabling/0/2/{sync}")
    add_knob(items, prefix + "_div", bounds, True, "Rate (Division)", f"IndexedEnabling/1/2/{sync}")
    return f"sw_lfo{number}_rate_qlink"

performance = []
performance_rows, performance_bounds, performance_labels = [], [], []
for stage in range(1, 5):
    y = 125 + (stage - 1) * 116
    panel(y, 100)
    performance_labels.append((38, y + 40, str(stage)))
    cutoff = f"sw_s{stage}_cutoff"
    resonance = f"sw_s{stage}_resonance"
    depth = lfo_prefix(stage) + "_depth"
    add_knob(performance, cutoff, (92, y + 18, 266, 64), True, "Filter Cutoff")
    add_knob(performance, resonance, (382, y + 18, 266, 64), True, "Resonance")
    rate = add_lfo_rate(performance, stage, (672, y + 18, 266, 64))
    add_knob(performance, depth, (962, y + 18, 266, 64), True, "LFO Depth")
    performance_rows.append((cutoff, resonance, rate, depth))
    performance_bounds.append(f"87 {y + 13} 1146 74")
page("Main", 0, 1, performance, performance_rows, performance_bounds, "Performance",
     "Tap Main to return. Each row controls its stage filter and matching LFO.", performance_labels)

def led_button(items, pid, text, index, count, bounds):
    width, height = bounds[2:]
    assets = []
    slug = "".join(c if c.isalnum() else "-" for c in text.lower())
    for active in (True, False):
        name = f"led-{width}x{height}-{slug}-{'on' if active else 'off'}.png"
        if not (skin / name).exists():
            image = Image.new("RGBA", (width, height))
            draw = ImageDraw.Draw(image)
            button_face(draw, (width, height), active)
            light = "#ffffff" if active else "#fafafa"
            draw.ellipse((9, height//2-4, 17, height//2+4), fill=light,
                         outline="#ffffff" if active else "#363636")
            draw.text((22, height//2), text, fill="#ffffff" if active else "#171717",
                      font=font(17, True), anchor="lm")
            image.save(skin / name)
        assets.append(name)
    param = by_id[pid]
    items.append(bound(text, "Button", g.button_data(*assets, index, count), bounds, param))

mode_labels = {
    "comp_mode": ("Peak", "RMS", "Punch", "OTT"),
    "filter_mode": ("Low-pass", "High-pass", "Band-pass", "Notch"),
    "sat_mode": ("Classic", "Tube", "Tape", "Trans.", "Digital"),
    "clip_mode": ("Soft", "Hard", "Asym.", "Fold"),
}

def stage_control(items, pid, caption, x, y):
    if pid.rsplit("_", 1)[-1] in ("comp", "sat", "clip", "filter"):
        add_toggle(items, pid, caption, (x, y + 12, 92, 42))
        items.append(label(caption, (x + 104, y + 9, 162, 44), caption, 23, align=CENTER))
        return
    if pid.endswith("_slope"):
        for i, name in enumerate(("12 dB/oct", "24 dB/oct")):
            led_button(items, pid, name, i, 2, (x + 136 * i, y + 12, 130, 38))
        return
    mode = next((labels for key, labels in mode_labels.items() if pid.endswith("_" + key)), None)
    if not mode:
        add_knob(items, pid, (x, y, 266, 64), True, caption, large=True)
        return
    for index, choice in enumerate(mode):
        led_button(items, pid, choice, index, len(mode),
                   (x + 89 * (index % 3), y + 34 * (index // 3), 87, 33))

def control_grid(items, groups, top=160, step=72, height=64):
    qrows, bounds = [], []
    for row, controls in enumerate(groups):
        y = top + row * step
        for column, control in enumerate(controls):
            if control:
                pid, caption = control
                add_knob(items, pid, (38 + column * 307, y, 266, height), True, caption)
        qrows.append(tuple(control[0] if control else None for control in controls))
    # These pages use four horizontal Q-Link banks. Each rectangle encloses one row.
    for row, controls in enumerate(groups):
        columns = [i for i, field in enumerate(controls) if field]
        if columns:
            bounds.append(f"{33 + min(columns)*307} {top - 5 + row*step} {(max(columns)-min(columns))*307+276} 74")
    return qrows, bounds

def processor_banks(columns, top, step, splits=(2, 2), height=64, touch_destinations=False):
    banks, bounds = [], []
    for side, controls in enumerate(columns):
        split = splits[side]
        for start, end in ((0, split), (split, len(controls))):
            group = controls[start:end]
            banks.append(tuple(pid for row in group for pid, _ in row
                               if not (touch_destinations and pid.endswith("_target"))))
            if group:
                width = (max(map(len, group)) - 1) * 307 + 276
                bounds.append(f"{33 + side*614} {top - 5 + start*step} {width} {(len(group)-1)*step+height+10}")
    return banks, bounds

def paired_page(tab, title, hint, index, sub, left, right, graph=()):
    items = list(graph)
    panel(115, 47 + 72 * max(len(left[1]), len(right[1])))
    sections = [(38 + i * 614, 124, heading) for i, (heading, _) in enumerate((left, right))]
    rows = []
    for row in range(max(len(left[1]), len(right[1]))):
        l = tuple(left[1][row]) if row < len(left[1]) else ()
        r = tuple(right[1][row]) if row < len(right[1]) else ()
        rows.append(l + (None,) * (2 - len(l)) + r)
    if 1 <= index <= 4 or (index == 5 and sub in (0, 3)):
        is_stage = index != 5
        if is_stage:
            panels[-1] = (115, 483)
        top = 162 if is_stage else 160
        step = (116 if len(rows) == 4 else 174) if is_stage else 72
        filter_page = is_stage and sub == 1
        for row, controls in enumerate(rows):
            for column, control in enumerate(controls):
                if not control:
                    continue
                pid, caption = control
                x = 38 + column * 307
                if is_stage and pid.endswith(("_comp_mode", "_clip_mode")):
                    choices = mode_labels[pid.split("_", 2)[-1]]
                    for choice, name in enumerate(choices):
                        led_button(items, pid, name, choice, len(choices),
                                   (38 + (column // 2)*614 + choice*143, top + 63, 135, 39))
                    continue
                if filter_page and column >= 2:
                    if pid.endswith("_filter_mode"):
                        for choice, name in enumerate(mode_labels["filter_mode"]):
                            led_button(items, pid, name, choice, 4, (652 + choice * 143, 373, 139, 38))
                        continue
                    y = 152 + row * 74
                else:
                    y = top + row * step
                stage_control(items, pid, caption, x, y)
        if index == 5 and sub == 0:
            qrows, bounds = processor_banks((left[1], right[1]), top, step, (2, 2), touch_destinations=True)
        elif filter_page:
            left_banks, left_bounds = processor_banks((left[1], []), top, step)
            right_banks, right_bounds = processor_banks(([], right[1]), 152, 74)
            qrows, bounds = left_banks[:2] + right_banks[2:], left_bounds + right_bounds
        else:
            qrows, bounds = processor_banks((left[1], right[1]), top, step, touch_destinations=index == 5)
    else:
        qrows, bounds = control_grid(items, rows)
    page(tab, index, sub, items, qrows, bounds, title, hint, sections)

FILTER_MODES = 4
FILTER_RESONANCES = (0, 0.5, 1)
FILTER_FRAMES = 21

def build_filter_graphs():
    width, height = 448, 108
    for mode in range(FILTER_MODES):
        for q, resonance in enumerate(FILTER_RESONANCES):
            damping = 1.41421356 + (0.25 - 1.41421356) * resonance
            for slope in range(2):
                strip = Image.new("RGB", (width, height * FILTER_FRAMES), "white")
                draw = ImageDraw.Draw(strip)
                for frame in range(FILTER_FRAMES):
                    cutoff = 20 * 1000 ** (frame / (FILTER_FRAMES - 1))
                    y = height * frame
                    draw.rectangle((0, y, width-1, y+height-1), outline="#b7b7bc")
                    draw.line((0, y+31, width-1, y+31), fill="#d6d6db")
                    points = []
                    for x in range(1, width - 1):
                        hz = 20 * 1000 ** ((x - 1) / (width - 3))
                        ratio = math.tan(math.pi * hz / 48000) / math.tan(math.pi * cutoff / 48000)
                        numer = (1, ratio*ratio, ratio, abs(1-ratio*ratio))[mode]
                        response = numer / math.hypot(1-ratio*ratio, damping*ratio)
                        db = 20 * (slope + 1) * math.log10(max(response, 1e-5))
                        points.append((x, y + round(31 - min(29, max(-74, db * 2)))))
                    draw.line(points, fill=color(INK), width=2)
                strip.save(skin / f"filter-{mode}-{q}-{slope}.png")

def filter_graph(prefix):
    mode, resonance, slope, cutoff, enabled = (
        by_id[prefix + suffix].handle for suffix in ("filter_mode", "resonance", "slope", "cutoff", "filter"))
    entries = [label("Response", (644, 415, 604, 24), "Filter response   /   20 Hz to 20 kHz", 19),
               g.entry("Bypassed response", "Label", g.label_data("Text", MUTED, 19, CENTER, "Filter bypassed"),
                       "650 444 592 145", "No", "Hide", "Always",
                       invalidating=[f"IndexedEnabling/0/2/{enabled}"])]
    for m in range(FILTER_MODES):
        for q in range(len(FILTER_RESONANCES)):
            for s in range(2):
                entries.append(g.entry("Filter response", "Image",
                    graph_image(f"filter-{m}-{q}-{s}.png", FILTER_FRAMES),
                    "650 444 592 145", "No", "Hide", "Always", remap=[("Data", cutoff)],
                    invalidating=[f"IndexedEnabling/{m}/4/{mode}", f"IndexedEnabling/{q}/3/{resonance}",
                                  f"IndexedEnabling/{s}/2/{slope}", f"IndexedEnabling/1/2/{enabled}"]))
    return entries

build_filter_graphs()

for stage in range(1, 5):
    prefix = f"sw_s{stage}_"
    def fields(*rows):
        return [[(prefix + pid, caption) for pid, caption in row] for row in rows]

    paired_page(f"Stage {stage}", f"Compressor and Saturation - Stage {stage}",
        "Tap the Stage tab again for Clipper and Filter.", stage, 0,
        ("Compressor", fields(
            (("comp", "Compressor"), ("comp_mode", "Mode")),
            (("threshold", "Threshold"), ("ratio", "Ratio")),
            (("attack", "Attack"), ("release", "Release")),
            (("knee", "Knee"), ("makeup", "Makeup Gain")))),
        ("Saturation", fields(
            (("sat", "Saturator"), ("sat_mode", "Mode")),
            (("sat_drive", "Drive"), ("character", "Character")),
            (("sat_level", "Sat Level"), ("input", "Stage Input")))))
    paired_page(f"Stage {stage}", f"Clipper and Filter - Stage {stage}",
        "Tap the Stage tab again for Processor Order.", stage, 1,
        ("Clipper", fields(
            (("clip", "Clipper"), ("clip_mode", "Mode")),
            (("clip_drive", "Drive"), ("clip_ceiling", "Ceiling")),
            (("clip_shape", "Shape"), ("output", "Stage Output")))),
        ("Filter", fields(
            (("filter", "Filter"), ("filter_mode", "Mode")),
            (("cutoff", "Cutoff"), ("resonance", "Resonance (Q)")),
            (("slope", "Slope"), ("filter_drive", "Filter Drive")))), filter_graph(prefix))
    order_controls, order_sections = [], []
    positions = []
    for i, (suffix, title) in enumerate((
            ("comp", "Compressor"), ("sat", "Saturation"), ("clip", "Clipper"), ("filter", "Filter"))):
        side, row = i % 2, i // 2
        x, y = 38 + side * 614, 122 + row * 172
        if side == 0:
            panel(y, 158)
        order_sections.append((x, y + 18, title))
        add_toggle(order_controls, prefix + suffix, title, (x, y + 64, 92, 42))
        pid = prefix + suffix + "_position"
        add_knob(order_controls, pid, (x + 140, y + 53, 266, 64), True, "Position", large=True)
        positions.append(pid)
    order_sections.append((38, 478, "Order presets"))
    for preset in range(1, 5):
        order_controls.append(button(str(preset), by_id[prefix + "order_preset"], preset, 5,
                                     (280 + (preset - 1) * 238, 465, 220, 52)))
    page(f"Stage {stage}", stage, 2, order_controls, [tuple(positions)],
         ["172 172 889 242"], f"Processor Order - Stage {stage}",
         "Choose a position from 1 to 4. The two processors swap places.", order_sections)

def envelope_graph(ids, title, bounds, attack_shape, control_rows):
    # Leave space for the enclosing panel and the MPC's Q-Link focus outline.
    x, width = bounds
    y = 115 + 47 + 72 * control_rows + 24
    data = g.obj(
        ("version", 1), ("envelopeType", "ADSR"), ("envelopeStyle", "WithoutHeader"),
        ("envelopeName", title), ("backgroundColour", WHITE), ("scaleColour", "ffd6d6db"),
        ("lineColour", INK), ("fillColour", "22171719"), ("highlightColour", MUTED),
        ("lineWidth", 3), ("handleWidth", 16), ("handleHeight", 16),
        ("handleShape", "Circle"), ("handleLineWidth", 2), ("handleLineColour", INK),
        ("handleFillColour", WHITE), ("handleTextColour", INK), ("handleLineWidthOnPressed", 2),
        ("handleLineColourOnPressed", INK), ("handleFillColourOnPressed", INK),
        ("handleTextColourOnPressed", WHITE), ("handleArrowLineColourOnPressed", INK),
        ("handleArrowFillColourOnPressed", WHITE),
        *((key + "Handle", by_id[pid].handle)
          for key, pid in zip(("attack", "decay", "sustain", "release"), ids)),
        ("attackShapeHandle", by_id[attack_shape].handle), ("decayShapeHandle", "Invalid"),
        ("releaseShapeHandle", "Invalid"), ("forceHideShapeHandles", False),
        ("forceCurveShape", 0.5), ("curveType", "Quadratic"))
    return [g.entry(title, "Envelope", data, rect((x, y, width, 598 - y)), "No", "Show", "Always")]


LFO_FRAMES = 13
SYNC_CYCLES = metadata["lfoSyncCycles"]
FREE_CYCLE_FRAMES = (1, 2, 3)
LFO_WIDTH, LFO_HEIGHT = 384, 172

def build_lfo_graphs():
    for shape in range(4):
        for polarity in range(2):
            for division, cycles in enumerate(SYNC_CYCLES):
                strip = Image.new("L", (LFO_WIDTH, LFO_HEIGHT * LFO_FRAMES), 255)
                draw = ImageDraw.Draw(strip)
                for frame in range(LFO_FRAMES):
                    y = frame * LFO_HEIGHT
                    depth = 2 * frame / (LFO_FRAMES - 1) - 1
                    draw.rectangle((0, y, LFO_WIDTH - 1, y + LFO_HEIGHT - 1), outline=185)
                    draw.line((0, y + 86, LFO_WIDTH - 1, y + 86), fill=205)
                    points = []
                    for x in range(8, LFO_WIDTH - 8):
                        position = cycles * (x - 8) / (LFO_WIDTH - 17)
                        phase = position % 1
                        signal = (math.sin(math.tau * phase), 1 - 4 * abs(phase - 0.5),
                                  2 * phase - 1, 1 if phase < 0.5 else -1)[shape]
                        if polarity:
                            signal = (signal + 1) * 0.5
                        points.append((x, round(y + 86 - 81 * signal * depth)))
                    draw.line(points, fill=23, width=3)
                strip.save(skin / f"lfo-{shape}-{polarity}-{division}.png")

def lfo_graph(prefix, x, width):
    shape_handle, polarity_handle, depth, sync, rate, division = (
        by_id[prefix + suffix].handle for suffix in ("_shape", "_polarity", "_depth", "_sync", "_rate", "_div"))
    entries = []
    for shape in range(4):
        for polarity in range(2):
            for synced, handle, frames in ((0, rate, FREE_CYCLE_FRAMES), (1, division, range(len(SYNC_CYCLES)))):
                for step, graph_frame in enumerate(frames):
                    entries.append(g.entry("LFO preview", "Image",
                        graph_image(f"lfo-{shape}-{polarity}-{graph_frame}.png", LFO_FRAMES),
                        rect((x, 412, width, 196)), "No", "Hide", "Always", remap=[("Data", depth)],
                        invalidating=[f"IndexedEnabling/{shape}/4/{shape_handle}",
                                      f"IndexedEnabling/{polarity}/2/{polarity_handle}",
                                      f"IndexedEnabling/{synced}/2/{sync}",
                                      f"IndexedEnabling/{step}/{len(frames)}/{handle}"]))
    return entries

build_lfo_graphs()

amp = [[("sw_attack", "Attack"), ("sw_amp_attack_shape", "Attack Shape")],
       [("sw_decay", "Decay"), ("sw_sustain", "Sustain")],
       [("sw_release", "Release"), ("sw_fm_ratio", "FM Ratio")]]
controllers = [[("sw_velocity_target", "Velocity Target"), ("sw_velocity_depth", "Velocity Depth")],
               [("sw_wheel_target", "Wheel Target"), ("sw_wheel_depth", "Wheel Depth")]]
paired_page("Modulation", "Amp Envelope",
    "Tap Modulation to cycle through the LFO and envelope panels.", 5, 0,
    ("Amp and oscillator", amp), ("MIDI controllers", controllers),
    envelope_graph(["sw_attack", "sw_decay", "sw_sustain", "sw_release"],
                   "Amp Envelope", (38, 1190), "sw_amp_attack_shape", len(amp)))

def lfo_page(numbers, sub, heading):
    items = []
    panel(115, 245)
    qrows, bounds, sections = [], [], []
    for side, number in enumerate(numbers):
        prefix = lfo_prefix(number)
        center = 640 if len(numbers) == 1 else (326 if side == 0 else 946)
        x = center - 287
        sync = by_id[prefix + "_sync"]
        graph_width = 520
        items.extend(lfo_graph(prefix, center - graph_width // 2, graph_width))
        sections.append((x, 124, f"LFO {number}"))
        for i, shape in enumerate(("Sine", "Triangle", "Saw", "Square")):
            led_button(items, prefix + "_shape", shape, i, 4, (center - 248 + 125 * i, 363, 122, 36))
        rate = add_lfo_rate(items, number, (x, 141, 266, 64))
        led_button(items, prefix + "_sync", "Tempo Sync", 1, 1, (x + 307, 153, 266, 40))
        add_knob(items, prefix + "_target", (x, 217, 266, 64), True, "Destination")
        add_knob(items, prefix + "_depth", (x + 307, 217, 266, 64), True, "Depth")
        for choice, name in enumerate(("Bipolar", "Unipolar")):
            led_button(items, prefix + "_polarity", name, choice, 2, (center - 133 + 136*choice, 300, 132, 40))
        qrows.extend([
            (rate, None, None, prefix + "_depth"),
            (prefix + "_polarity",),
        ])
        bounds.extend((f"{x - 5} 136 583 150", f"{center - 138} 297 276 46"))
    page("Modulation", 5, sub, items, qrows, bounds, heading,
         "Tap an LED to select a shape. The graph changes in steps with rate or beat division.", sections)

lfo_page((1, 2), 1, "LFO 1 and LFO 2")
lfo_page((3, 4), 2, "LFO 3 and LFO 4")

def envelope_controls(number):
    return [[(f"sw_env{number}_{suffix}", caption) for suffix, caption in row] for row in (
        (("attack", "Attack"), ("attack_shape", "Attack Shape")),
        (("decay", "Decay"), ("sustain", "Sustain")),
        (("release", "Release"), ("depth", "Depth")),
        (("target", "Destination"),),
    )]

envelopes = [envelope_controls(n) for n in (1, 2)]
paired_page("Modulation", "Modulation Envelopes",
    "Drag either envelope or use its ADSR controls.", 5, 3,
    ("Envelope 1", envelopes[0]), ("Envelope 2", envelopes[1]),
    [entry for n in (1, 2) for entry in envelope_graph(
        [f"sw_env{n}_{stage}" for stage in ("attack", "decay", "sustain", "release")],
        f"Envelope {n}", (38 + (n - 1) * 614, 575), f"sw_env{n}_attack_shape",
        len(envelopes[n - 1]))])

defs = [("Dial", knob_definition(False)), ("DialMenu", knob_definition(False, True)),
        ("WideDial", knob_definition(True)), ("WideDialMenu", knob_definition(True, True)),
        ("knob overlay", g.overlay_component("KnobOverlay", g.knob_overlay_data(), PAPER)),
        ("menu overlay", g.overlay_component("MenuOverlay", g.menu_overlay_data(), PAPER))]
defs.extend((name, knob_definition(*settings)) for name, settings in captions.items())
tui = g.obj(("pageData", g.obj(
    ("version", 1),
    ("componentDefinitions", g.obj(("version", 2), ("importFiles", []),
        ("localComponentDefinitions", [g.obj(("key", name), ("value", definition)) for name, definition in defs]))),
    ("replacementStrings", [g.obj(("key", p.handle), ("value", p.choices)) for p in params if p.is_discrete]),
    ("info", g.obj(("version", 1), ("type", "CompleteDescription"))), ("tabs", tabs))))
qlinks = g.obj(("version", 4), ("info", g.obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", g.obj(("version", 4), ("map", maps))),
               ("Program Mode Q-Links", g.Obj((f"Q-Link {i}", i - 1) for i in range(1, 17))))
(skin / "TUI.json").write_text(g.dump_json(tui) + "\n", encoding="utf-8")
(skin / "Q-Links.json").write_text(g.dump_json(qlinks) + "\n", encoding="utf-8")

# Render the same root controls at their saved defaults for desktop inspection.
def render_preview(index, sub, path, overrides=None):
    with Image.open(skin / f"page-{index}-{sub}.png") as image:
        preview = image.copy()
    draw = ImageDraw.Draw(preview)
    values = {p.handle: (p, raw) for p, raw in zip(params, raw_params)}
    with Image.open(skin / "sinwarp-knob.png") as image:
        film = image.convert("RGBA")
    for item in preview_pages[(index, sub)]:
        item = dict(item)
        comp = dict(item["componentData"])
        data = dict(comp["data"])
        bounds = dict(item["bounds"])
        conditions = bounds.get("additionalInvalidatingHandles", ())
        for condition in conditions:
            _, step, count, handle = condition.split("/", 3)
            default = (overrides or {}).get(handle, values[handle][0].default)
            if round(default * (int(count) - 1)) != int(step):
                break
        else:
            conditions = ()
        if conditions:
            continue
        x, y, width, height = map(int, bounds["bounds"].split())
        mapping = dict(item["handle remapping"])["map"]
        param, raw = values[dict(mapping[0])["value"]] if mapping else (None, {})
        kind = comp["type"]
        if kind == "Image":
            if data.get("imageType") == "FilmStrip" and param:
                frame_count = data["numFrames"]
                frame = round((overrides or {}).get(param.handle, param.default) * (frame_count - 1))
                with Image.open(skin / data["image"]) as strip:
                    frame_height = strip.height // frame_count
                    asset = strip.crop((0, frame * frame_height, strip.width, (frame + 1) * frame_height))
                    asset = asset.convert("RGBA").resize((width, height), Image.Resampling.LANCZOS)
                    preview.paste(asset, (x, y), asset)
        elif kind == "Label":
            text = data["text"]
            style = dict(data["textStyle"])
            size = int(dict(style["font"])["height"])
            if style["justification"] == CENTER:
                draw.text((x + width / 2, y + height / 2), text, font=font(size, size >= 23),
                          fill=color(style["colour"]), anchor="mm")
                continue
            right = style["justification"] == "right"
            draw.text((x + width if right else x, y + 3), text, font=font(size, size >= 23),
                      fill=color(style["colour"]), anchor="ra" if right else "la")
        elif kind in ("Knob", "Envelope"):
            continue
        elif kind == "Button":
            on = round(param.default * (len(param.choices) - 1)) == data["buttonId"]
            with Image.open(skin / data["onImage" if on else "offImage"]) as asset:
                rgba = asset.convert("RGBA")
                preview.paste(rgba, (x, y), rgba)
        else:
            frame = round(param.default * 100)
            asset = film.crop((0, DIAL_FRAME * frame, DIAL_FRAME, DIAL_FRAME * (frame + 1)))
            large = kind.endswith(" Large")
            size = 62 if large else SMALL_DIAL_FRAME
            asset = asset.resize((size, size), Image.Resampling.LANCZOS)
            preview.paste(asset, (x + 2, y + (64 - size) // 2), asset)
            name = captions[kind][2] if kind in captions else param.name
            value = param.choices[round(param.default * (len(param.choices) - 1))] if param.choices else raw["display"]
            wide = kind.startswith("Wide")
            offset = 72 if large else (67 if wide else 57)
            _, _, _, _, title_size, value_size = captions[kind]
            draw.text((x + offset, y + 1), name, font=font(title_size), fill=color(INK))
            if "Menu" in kind:
                preview.paste(chevron, (x + (232 if wide else 159), y + 39), chevron)
            draw.text((x + offset, y + 31), value, font=font(value_size, True), fill=color(INK))
    preview.save(path)

render_preview(0, 0, args.preview)
render_preview(1, 2, args.preview.with_name("SinWarp-Order-Preview.png"))
render_preview(0, 0, args.preview.with_name("SinWarp-Reordered-Main-Preview.png"),
               {by_id[f"sw_s1_{field}_position"].handle: slot / 3
                for field, slot in (("comp", 1), ("sat", 0), ("clip", 3), ("filter", 2))})
render_preview(0, 1, args.preview.with_name("SinWarp-Performance-Preview.png"))
render_preview(0, 0, args.preview.with_name("SinWarp-Bypass-Preview.png"),
               {by_id[pid].handle: 0 for pid in ("sw_s1_comp", "sw_s2_sat", "sw_s3_clip", "sw_s4_filter")})
render_preview(1, 0, args.preview.with_name("SinWarp-Stage-Preview.png"))
render_preview(1, 1, args.preview.with_name("SinWarp-Filter-Preview.png"))
render_preview(1, 2, args.preview.with_name("SinWarp-Order-Preview.png"))

# Open MPC's Instruments-browser convention also needs a loadable preset behind the tile.
logo_path = Path(__file__).resolve().parents[1] / "assets" / "SinWarp Wave Logo.png"
with Image.open(logo_path) as asset:
    logo = asset.convert("RGBA")
logo = logo.crop(logo.getchannel("A").getbbox())
logo.thumbnail((246, 86), Image.Resampling.LANCZOS)
tile = Image.new("RGB", (270, 110), "white")
tile.paste(logo, ((tile.width - logo.width)//2, (tile.height - logo.height)//2), logo)
artwork = skin / "browser_images" / "soundsmode.png"
artwork.parent.mkdir(exist_ok=True)
tile.save(artwork)
tile.save(args.preview.with_name("SinWarp-Grid-Artwork.png"))

manifest = json.loads((skin.parent / "plugin.json").read_text(encoding="utf-8-sig"))
uid = manifest["uid"].encode("ascii")
version = metadata["effectVersion"]
alphabet = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
preset_dir = skin.parent / "Presets"
preset_dir.mkdir(exist_ok=True)
for index, program in enumerate(metadata["programs"]):
    name = program["name"]
    chunk = bytes.fromhex(program["state"])
    # VST2 bank envelope and JUCE MemoryBlock's least-significant-bit-first encoding.
    payload = struct.pack(">4sI4sI4sII128xI", b"CcnK", 0, b"FBCh", 1, uid, version, 1, len(chunk)) + chunk
    bits = int.from_bytes(payload, "little")
    encoded = "".join(alphabet[(bits >> offset) & 63] for offset in range(0, len(payload) * 8, 6))
    preset = ET.Element("pluginstate")
    ET.SubElement(preset, "version", file="1")
    ET.SubElement(preset, "PLUGIN", name=manifest["name"], descriptiveName=manifest["name"], format="VST",
                  category="Synth", manufacturer=manifest["manufacturer"], version=manifest["version"],
                  file=f"/storage/VST2 Plugins/{skin.parent.name}/{manifest['file64']}",
                  uid=uid.hex(), isInstrument="1", fileTime="0", infoUpdateTime="0",
                  numInputs="0", numOutputs="2", isShell="0")
    ET.SubElement(preset, "preset").text = name
    ET.SubElement(preset, "state").text = f"{len(payload)}.{encoded}"
    ET.ElementTree(preset).write(preset_dir / f"{index:04d}-{name}.xpl", encoding="utf-8", xml_declaration=True)
