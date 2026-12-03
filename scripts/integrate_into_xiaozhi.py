#!/usr/bin/env python3
"""把 voice_memory 组件集成进 xiaozhi-esp32 源码树。

用法:
    python3 scripts/integrate_into_xiaozhi.py /path/to/xiaozhi-esp32

脚本会做四件事（可重复执行，不会重复插入）:
  1. 复制 components/voice_memory 到 <xiaozhi>/components/voice_memory
  2. 复制 board 启动文件到 main/boards/waveshare/esp32-s3-epaper-1.54/
  3. 在板级构造函数末尾调用 StartVoiceMemoryAssistant()
  4. main/CMakeLists.txt 增加 voice_memory 依赖，并开启 HTTPD WebSocket
"""

import os
import shutil
import sys

BOARD_DIR = "main/boards/waveshare/esp32-s3-epaper-1.54"
BOARD_SRC = os.path.join(BOARD_DIR, "waveshare-s3-epaper-1.54.cc")
COMPONENT_DST = "components/voice_memory"


def die(message):
    print("错误: " + message)
    sys.exit(1)


def read(path):
    with open(path, "r", encoding="utf-8") as handle:
        return handle.read()


def write(path, text):
    with open(path, "w", encoding="utf-8") as handle:
        handle.write(text)


def insert_once(text, marker, anchor, addition):
    if marker in text:
        return text, False
    if anchor not in text:
        die("找不到插入锚点: " + anchor.strip())
    return text.replace(anchor, anchor + addition, 1), True


def patch_board(board_path):
    text = read(board_path)
    changed = False

    if '#include "voice_memory_boot.h"' not in text:
        anchor = '#include "mcp_server.h"\n'
        if anchor not in text:
            die("板级文件缺少 mcp_server.h include")
        text = text.replace(anchor, anchor + '#include "voice_memory_boot.h"\n', 1)
        changed = True

    if "StartVoiceMemoryAssistant();" not in text:
        anchor = (
            "        InitializeButtons();\n"
            "        InitializeTools();\n"
            "        InitializeLcdDisplay();\n"
            "    }"
        )
        replacement = (
            "        InitializeButtons();\n"
            "        InitializeTools();\n"
            "        InitializeLcdDisplay();\n"
            "        StartVoiceMemoryAssistant();\n"
            "    }"
        )
        if anchor not in text:
            die("找不到板级构造函数中的初始化序列")
        text = text.replace(anchor, replacement, 1)
        changed = True

    if changed:
        write(board_path, text)
    return changed


def patch_cmake(cmake_path):
    text = read(cmake_path)
    if "voice_memory" in text:
        return False
    lines = text.splitlines(keepends=True)
    for index, line in enumerate(lines):
        if line.strip() == "fatfs":
            indent = line[: len(line) - len(line.lstrip())]
            lines.insert(index + 1, indent + "voice_memory\n")
            write(cmake_path, "".join(lines))
            return True
    die("main/CMakeLists.txt 的 PRIV_REQUIRES 中找不到 fatfs 依赖")


def ensure_sdkconfig(path):
    """在 sdkconfig.defaults / sdkconfig 中确保 WebSocket 支持开启。"""
    if not os.path.exists(path):
        return False
    text = read(path)
    if "CONFIG_HTTPD_WS_SUPPORT=y" in text:
        return False
    if "CONFIG_HTTPD_WS_SUPPORT=" in text:
        text = text.replace("CONFIG_HTTPD_WS_SUPPORT=n", "CONFIG_HTTPD_WS_SUPPORT=y")
        write(path, text)
        return True
    if text and not text.endswith("\n"):
        text += "\n"
    text += "CONFIG_HTTPD_WS_SUPPORT=y\n"
    write(path, text)
    return True


def main():
    if len(sys.argv) < 2:
        die("请提供 xiaozhi-esp32 目录，例如: python3 scripts/integrate_into_xiaozhi.py ../xiaozhi-esp32")
    xiaozhi = os.path.abspath(sys.argv[1])
    if not os.path.isdir(xiaozhi):
        die("目录不存在: " + xiaozhi)

    script_dir = os.path.dirname(os.path.abspath(__file__))
    project = os.path.dirname(script_dir)

    if not os.path.isdir(os.path.join(xiaozhi, "main")) or not os.path.isfile(
        os.path.join(xiaozhi, BOARD_SRC)
    ):
        die("这看起来不是 xiaozhi-esp32 源码根目录: " + xiaozhi)

    # 1. 复制组件
    src_component = os.path.join(project, "components", "voice_memory")
    dst_component = os.path.join(xiaozhi, COMPONENT_DST)
    if os.path.isdir(dst_component):
        shutil.rmtree(dst_component)
    shutil.copytree(
        src_component,
        dst_component,
        ignore=shutil.ignore_patterns("third_party", "*.o", ".sim-build"),
    )
    print("[1/4] 组件已复制 ->", dst_component)

    # 2. 复制板级启动文件
    board_dir = os.path.join(xiaozhi, BOARD_DIR)
    for name in ("voice_memory_boot.cc", "voice_memory_boot.h", "cat_face.h"):
        source = os.path.join(project, "integration", name)
        if os.path.exists(source):
            shutil.copy2(source, os.path.join(board_dir, name))
    print("[2/4] 板级启动文件已复制 ->", board_dir)

    # 3. 修改板级构造函数
    board_path = os.path.join(xiaozhi, BOARD_SRC)
    if patch_board(board_path):
        print("[3/4] 已插入 StartVoiceMemoryAssistant() 调用")
    else:
        print("[3/4] 板级文件已是最新，跳过")

    # 4. 修改 CMake 与 sdkconfig
    if patch_cmake(os.path.join(xiaozhi, "main", "CMakeLists.txt")):
        print("[4/4] main/CMakeLists.txt 已加入 voice_memory 依赖")
    else:
        print("[4/4] main/CMakeLists.txt 已包含依赖，跳过")

    for cfg in ("sdkconfig.defaults", "sdkconfig"):
        path = os.path.join(xiaozhi, cfg)
        if ensure_sdkconfig(path):
            print("      %s 已开启 CONFIG_HTTPD_WS_SUPPORT" % cfg)

    print(
        """
完成。接下来:
  cd %s
  idf.py set-target esp32s3
  idf.py menuconfig
      Board Type -> Waveshare ESP32-S3-e-Paper-1.54 V2
      Component config -> Voice Memory Assistant -> 确认 SD 引脚 (CLK=39 CMD=41 D0=40)
  idf.py build
  idf.py -p /dev/cu.usbmodem* flash monitor

设备启动后，同一 Wi-Fi 下打开 http://<设备IP>/ 即可管理待办与知识库。
"""
        % xiaozhi
    )


if __name__ == "__main__":
    main()
