"""Erzeugt LVGL-8-Schriften mit Umlauten aus der Montserrat-Datei der LVGL-Library.
Aufruf:  python make_fonts.py <pfad/zu/Montserrat-Medium.ttf> <zielordner>"""
import sys, os
from PIL import Image, ImageDraw, ImageFont

TEXT = list(range(32, 127)) + list(range(160, 256)) + [0x2013, 0x2014, 0x2018, 0x2019, 0x201A, 0x201C, 0x201D, 0x201E, 0x2022, 0x2026, 0x20AC]
DIGITS = [32] + [ord(c) for c in "0123456789:"]

def build(ttf, out, name, size, cps, fallback):
    font = ImageFont.truetype(ttf, size)
    ascent, descent = font.getmetrics()
    bitmap, glyphs = [], ["{0, 0, 0, 0, 0, 0}"]
    for cp in cps:
        ch = chr(cp)
        x0, y0, x1, y1 = font.getbbox(ch, anchor="ls")
        w, h = max(0, x1 - x0), max(0, y1 - y0)
        px = []
        if w and h:
            img = Image.new("L", (w, h), 0)
            ImageDraw.Draw(img).text((-x0, -y0), ch, font=font, fill=255, anchor="ls")
            px = [(v + 8) // 17 for v in img.tobytes()]
        glyphs.append("{%d, %d, %d, %d, %d, %d}" % (len(bitmap), round(font.getlength(ch) * 16), w, h, x0, -y1))
        if len(px) % 2:
            px.append(0)
        bitmap += [(px[i] << 4) | px[i + 1] for i in range(0, len(px), 2)]
    first = cps[0]
    rest = [c - first for c in cps]
    fb = "&" + fallback if fallback else "NULL"
    with open(os.path.join(out, name + ".c"), "w", encoding="utf-8") as f:
        f.write("// Automatisch erzeugt von tools/make_fonts.py (Montserrat, SIL Open Font License)\n#include <lvgl.h>\n\n")
        if fallback and "de_" in fallback:
            f.write("LV_FONT_DECLARE(%s);\n\n" % fallback)
        f.write("static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {\n")
        for i in range(0, len(bitmap), 20):
            f.write(" " + ",".join("0x%02x" % b for b in bitmap[i:i + 20]) + ",\n")
        f.write("};\n\nstatic const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {\n " + ",\n ".join(glyphs) + "\n};\n\n")
        f.write("static const uint16_t unicode_list[] = {%s};\n\n" % ",".join(map(str, rest)))
        f.write("static const lv_font_fmt_txt_cmap_t cmaps[] = {{ .range_start = %d, .range_length = %d, .glyph_id_start = 1,\n"
                "    .unicode_list = unicode_list, .glyph_id_ofs_list = NULL, .list_length = %d, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY }};\n\n"
                % (first, rest[-1] + 1, len(rest)))
        f.write("static lv_font_fmt_txt_glyph_cache_t cache;\n")
        f.write("static const lv_font_fmt_txt_dsc_t dsc = { .glyph_bitmap = glyph_bitmap, .glyph_dsc = glyph_dsc, .cmaps = cmaps,\n"
                "    .kern_dsc = NULL, .kern_scale = 0, .cmap_num = 1, .bpp = 4, .kern_classes = 0, .bitmap_format = 0, .cache = &cache };\n\n")
        f.write("const lv_font_t %s = { .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt, .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,\n"
                "    .line_height = %d, .base_line = %d, .subpx = LV_FONT_SUBPX_NONE, .underline_position = -2, .underline_thickness = 1,\n"
                "    .dsc = &dsc, .fallback = %s };\n" % (name, ascent + descent, descent, fb))
    print(name, len(bitmap), "Bytes")

ttf, out = sys.argv[1], sys.argv[2]
build(ttf, out, "font_de_20", 20, TEXT, "lv_font_montserrat_20")
build(ttf, out, "font_de_28", 28, TEXT, "lv_font_montserrat_28")
build(ttf, out, "font_de_44", 44, TEXT, "font_de_28")
build(ttf, out, "font_digits_110", 110, DIGITS, None)
build(ttf, out, "font_digits_56", 56, DIGITS, None)
