"""Generate the menu label atlas and keep the INI hit boxes and shader layout in sync."""
from pathlib import Path
import re
import sys

from PIL import Image, ImageDraw, ImageFont


# Each slider is (label, persistent variable, minimum, maximum, default).
EFFECTS = (
    ("Form Shading", "enabled", 1, (
        ("Shading View", "shading_view"),
        ("Intensity", "strength", 0, 2, 1),
        ("Directional light", "directional", 0, 2, 1),
        ("Grazing angle", "grazing", 0, 2, 1),
    )),
    ("Exposure", "exposure_on", 0, (("Exposure (EV)", "exposure", -3, 3, 0),)),
    ("Contrast", "contrast_on", 1, (("Contrast", "contrast", 0, 2, 1),)),
    ("Saturation", "saturation_on", 1, (("Saturation", "saturation", 0, 2, 1),)),
    ("Vibrance", "vibrance_on", 0, (("Vibrance", "vibrance", -1, 1, 0),)),
    ("Gamma", "gamma_on", 0, (("Gamma", "gamma", 0.5, 2, 1),)),
    ("Temperature and Tint", "balance_on", 0, (
        ("Temperature", "temperature", -1, 1, 0),
        ("Tint", "tint", -1, 1, 0),
    )),
    ("Highlights and Shadows", "ranges_on", 0, (
        ("Highlights", "highlights", -1, 1, 0),
        ("Shadows", "shadows", -1, 1, 0),
    )),
    ("Tone Curves", "curves_on", 0, (
        ("Black point", "black_point", 0, 0.25, 0),
        ("White point", "white_point", 0.75, 1, 1),
        ("Midtones", "midtones", -1, 1, 0),
    )),
    ("CAS Sharpening", "cas_on", 0, (("Strength", "sharpness", 0, 1, 0),)),
)
GRADE = {
    "x254": "saturation", "y254": "contrast", "w254": "exposure",
    "x245": "vibrance", "y245": "gamma", "z245": "temperature", "w245": "tint",
    "x246": "highlights", "y246": "shadows", "z246": "black_point", "w246": "white_point",
    "x247": "midtones", "y247": "sharpness",
}
ROOT = Path(__file__).resolve().parents[1] / "mod" / "ZZZ_FormShading"
FONT_DIR = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("/usr/share/fonts/truetype/open-sans")
ROW = 34
SCALE = 2
labels = []


def row(text, x, y, size, weight="Semibold"):
    labels.append((text, x, y, size, weight))
    return (len(labels) - 1) * ROW


def bind(values):
    return [
        *(f"local $saved_{slot} = {slot}" for slot in values),
        *(f"{slot} = {value}" for slot, value in values.items()),
        f"draw = {6 if 'x220' in values else 3}, 0",
        *(f"{slot} = $saved_{slot}" for slot in values),
    ]


def write_ini(sections):
    path = ROOT / "FormShading.ini"
    source = path.read_text()
    for section, lines in sections.items():
        pattern = rf"^( *)((?:; BEGIN GENERATED {section})\n).*?^ *; END GENERATED {section}$"
        source, count = re.subn(pattern, lambda m: m[1] + m[2] + "\n".join(
            m[1] + line if line else "" for line in lines
        ) + "\n" + m[1] + f"; END GENERATED {section}", source, flags=re.M | re.S)
        assert count == 1, section
    path.write_text(source)


def generate():
    title = row("ZZZ Graphics Suite", 18, 7, 20, "Bold")
    global_label = row("Enable effects", 24, 8, 14)
    reset_all = row("Reset all", 229, 8, 14)
    reset = row("Reset", 31, 9, 13)
    params = {"shading_view": 0}
    settings = ["global persist $suite_enabled = 1"]
    measure = ["[CommandListMeasureList]", f"$scroll_max = {len(EFFECTS) * ROW} - 372"]
    click = ["[CommandListEffectClick]", "$row_base = 0"]
    actions = []
    reset_lines = ["[CommandListResetAll]", "$suite_enabled = 1"]
    sliders = []
    menu_values = {}
    grade_values = {}
    grade_checks = []
    module_rows = []
    curves = []
    slider_id = 0

    for i, (name, toggle, default, controls) in enumerate(EFFECTS):
        header = row(name, 40, 8, 15, "Bold")
        expanded = f"$open_{i}"
        settings += [f"global persist ${toggle} = {default}", f"global {expanded} = 0"]
        reset_lines += [f"${toggle} = {default}", f"{expanded} = 0", f"run = CommandListResetEffect{i}"]
        extra = ROW * (len(controls) + 1)
        measure += [f"if ${toggle} && {expanded}", f"    $scroll_max = $scroll_max + {extra}", "endif"]
        click += [
            f"if $list_y >= $row_base && $list_y < $row_base + {ROW}",
            "    if $menu_x >= 256",
            f"        ${toggle} = !${toggle}",
            f"        if !${toggle}",
            f"            {expanded} = 0",
            *(["            $shading_view = 0"] if i == 0 else []),
            "        endif",
            f"    elif ${toggle}",
            f"        {expanded} = !{expanded}",
            "    endif",
            "    $list_y = -1",
            "endif",
            f"$row_base = $row_base + {ROW}",
            f"if ${toggle} && {expanded}",
        ]
        reset_effect = [f"[CommandListResetEffect{i}]"]
        module_rows.append((header, len(controls)))
        menu_values[f"x{220+i}"] = f"${toggle} + 2 * {expanded}"
        differences = []
        for j, (component, control) in enumerate(zip("yzw" if i else "vyzw", controls)):
            label, variable, *limits = control
            label_row = row(label, 24, 3 if limits else 9, 13)
            hit = f"$list_y >= $row_base + {ROW*j} && $list_y < $row_base + {ROW*(j+1)}"
            if limits:
                low, high, neutral = limits
                slider_id += 1
                click += [f"    if {hit} && $list_y >= $row_base + {ROW*j+15}",
                          f"        $dragging = {slider_id}", "    endif"]
                sliders += [f"{'if' if slider_id == 1 else 'elif'} $dragging == {slider_id}",
                            f"    ${variable} = round(100 * ({low} + {high-low} * $fraction)) / 100"]
                menu_values[f"{component}{220+i}"] = f"${variable}"
                params[variable] = neutral
                differences.append(f"${variable} != {neutral}")
                grade_values[variable] = f"${toggle} * (${variable} - {neutral}) + {neutral}"
            else:
                low, high, neutral = 0, 1, 0
                click += [f"    if {hit}", "        $shading_view = !$shading_view", "    endif"]
                menu_values["w251"] = "$shading_view"
            curves.append((label_row, low, high, int(bool(limits))))
            reset_effect += [f"${variable} = {neutral}"]
        click += [
            f"    if $list_y >= $row_base + {extra-ROW} && $list_y < $row_base + {extra} && $menu_x < 110",
            f"        run = CommandListResetEffect{i}",
            "    endif",
            f"    $row_base = $row_base + {extra}",
            "endif",
        ]
        actions += reset_effect + [""]
        if i:
            grade_checks.append(f"(${toggle} && ({' || '.join(differences)}))")

    settings += [f"global persist ${name} = {value}" for name, value in params.items()]
    measure += ["if $scroll_max < 0", "    $scroll_max = 0", "endif",
                "if $scroll > $scroll_max", "    $scroll = $scroll_max", "endif"]
    sliders += ["endif"]
    write_ini({
        "SETTINGS": settings,
        "SLIDERS": sliders,
        "ACTIONS": measure + [""] + click + [""] + reset_lines + [""] + actions,
        "MENU PARAMETERS": bind(menu_values),
        "GRADE GUARD": ["[CommandListCheckGrade]", "if " + " || ".join(grade_checks)],
        "GRADE PARAMETERS": bind({slot: grade_values[name] for slot, name in GRADE.items()}),
    })

    digit_row = len(labels) * ROW
    image = Image.new("L", (336 * SCALE, (digit_row + 18) * SCALE))
    canvas = ImageDraw.Draw(image)

    def put(text, x, y, size, weight, anchor="lt"):
        font = ImageFont.truetype(str(FONT_DIR / f"OpenSans-{weight}.ttf"), size * SCALE)
        canvas.text((x * SCALE, y * SCALE), text, font=font, fill=255, anchor=anchor)

    for i, (text, x, y, size, weight) in enumerate(labels):
        put(text, x, i * ROW + y, size, weight)
    for i, glyph in enumerate("0123456789.-"):
        put(glyph, i * 10 + 5, digit_row + 12, 13, "Semibold", "ms")
    image.save(ROOT / "MenuLabels.png", optimize=True)

    header = "// Generated by tools/render_menu_labels.py.\n"
    header += f"static const uint EffectCount = {len(EFFECTS)};\n"
    for name, offset in (("TitleLabel", title), ("GlobalLabel", global_label),
                         ("ResetAllLabel", reset_all), ("ResetLabel", reset), ("DigitLabel", digit_row)):
        header += f"static const float {name} = {offset};\n"
    module_data = ", ".join(f"uint2({a}, {b})" for a, b in module_rows)
    control_data = ",\n    ".join(f"float4({a}, {b}, {c}, {d})" for a, b, c, d in curves)
    header += f"static const uint2 Modules[EffectCount] = {{ {module_data} }};\n"
    header += f"static const float4 Controls[{len(curves)}] = {{\n    {control_data}\n}};\n"
    (ROOT / "MenuEffects.hlsli").write_text(header)


if __name__ == "__main__":
    generate()
