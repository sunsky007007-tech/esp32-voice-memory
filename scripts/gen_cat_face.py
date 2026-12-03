#!/usr/bin/env python3
"""把猫头像 PNG 转成 LVGL 可直接使用的 RGB565 图片头文件。

用法:
    python3 scripts/gen_cat_face.py <头像.png> [输出路径]

生成三种表情（neutral/happy/sad），只改嘴巴区域，其余像素保持一致。
"""

import sys
import os
from PIL import Image, ImageDraw

SIZE = 76
# 原图 410x410 下的嘴巴区域（含销毁区域）
MOUTH_ERASE = (156, 250, 252, 286)
# 开心：∪ 形笑嘴；不开心：∩ 形撇嘴
SMILE_BOX = (162, 244, 246, 292)
FROWN_BOX = (162, 250, 246, 296)
STROKE = 12


def make_variant(base, mood):
    img = base.copy()
    if mood == "neutral":
        return img
    draw = ImageDraw.Draw(img)
    draw.rectangle(MOUTH_ERASE, fill=255)
    if mood == "happy":
        draw.arc(SMILE_BOX, start=0, end=180, fill=0, width=STROKE)
    else:
        draw.arc(FROWN_BOX, start=180, end=360, fill=0, width=STROKE)
    return img


def to_rgb565(img):
    small = img.convert("L").resize((SIZE, SIZE), Image.LANCZOS)
    data = bytearray()
    px = small.load()
    for y in range(SIZE):
        for x in range(SIZE):
            value = 0xFFFF if px[x, y] >= 128 else 0x0000
            data += bytes((value & 0xFF, value >> 8))
    return data


def emit_array(out, name, data):
    out.write("static const uint8_t %s_map[%d] = {\n" % (name, len(data)))
    for i in range(0, len(data), 20):
        out.write("    " + ",".join("0x%02x" % b for b in data[i:i + 20]) + ",\n")
    out.write("};\n")
    out.write(
        "static const lv_image_dsc_t %s = {\n"
        "    {LV_IMAGE_HEADER_MAGIC, LV_COLOR_FORMAT_RGB565, 0, %d, %d, %d, 0},\n"
        "    %d,\n"
        "    %s_map,\n"
        "    NULL,\n"
        "    NULL,\n"
        "};\n\n" % (name, SIZE, SIZE, SIZE * 2, len(data), name)
    )


def main():
    if len(sys.argv) < 2:
        print("用法: python3 scripts/gen_cat_face.py <头像.png> [输出路径]")
        sys.exit(1)
    source = sys.argv[1]
    project = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    output = sys.argv[2] if len(sys.argv) > 2 else os.path.join(
        project, "integration", "cat_face.h")

    base = Image.open(source).convert("L")
    variants = {
        "cat_face_neutral": to_rgb565(make_variant(base, "neutral")),
        "cat_face_happy": to_rgb565(make_variant(base, "happy")),
        "cat_face_sad": to_rgb565(make_variant(base, "sad")),
    }

    os.makedirs(os.path.dirname(output), exist_ok=True)
    with open(output, "w", encoding="utf-8") as out:
        out.write("// 由 scripts/gen_cat_face.py 生成，请勿手工修改\n")
        out.write("#pragma once\n#include <lvgl.h>\n\n")
        for name, data in variants.items():
            emit_array(out, name, data)
    print("已生成:", output)
    for name, data in variants.items():
        print("  %s %d bytes" % (name, len(data)))


if __name__ == "__main__":
    main()
