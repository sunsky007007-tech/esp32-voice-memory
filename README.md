# ESP32 语音记忆助手

在 **Waveshare ESP32-S3-ePaper-1.54 V2** 上，基于 [xiaozhi-esp32](https://github.com/78/xiaozhi-esp32) 实现的本地语音记忆助手：用说话记待办、日程、灵感和知识，数据全部保存在设备 SD 卡，并提供局域网网页管理端。

![board](https://img.shields.io/badge/board-ESP32--S3%20ePaper%201.54%20V2-black)
![idf](https://img.shields.io/badge/ESP--IDF-v6.1-blue)
![license](https://img.shields.io/badge/license-MIT-green)

## 功能

- **语音记录**：待办 / 日程 / 灵感 / 知识，支持周期规则（RRULE）
- **13 个 MCP 工具**：`self.todo.*`、`self.idea.*`、`self.knowledge.*`、`self.query.summary`
- **本地优先**：数据以 JSON 存在 SD 卡，断网也能读写
- **网页管理**：日历、待办、灵感、知识、导出与备份，WebSocket 实时提醒
- **WiFi 记忆**：保留最近 5 个配网过的网络，语音「切换到 WiFi xxx」直接切换
- **墨水屏 UI**：常驻猫头像（随情绪换嘴型）+ 今日状态卡 + 对话字幕
- **主机仿真**：核心逻辑与 ESP-IDF 解耦，170 项断言可在电脑上直接跑

## 硬件

| 项目 | 规格 |
|---|---|
| 主控 | ESP32-S3，8MB Flash + 8MB PSRAM |
| 屏幕 | 1.54 寸单色墨水屏，200×200 |
| 存储 | microSD（FAT32），SDMMC 1-line：CLK=39 / CMD=41 / D0=40 |
| 网络 | 2.4GHz WiFi |

## 架构

```
xiaozhi-esp32 主固件
├── 板级集成层  integration/voice_memory_boot.cc
│   ├── SD 卡挂载
│   ├── 13 个 MCP 工具注册
│   ├── 提醒任务（提前 5 分钟）
│   ├── 墨水屏状态卡（60s）
│   └── 联网后启动 Web 服务（80 端口）
└── 组件 components/voice_memory
    ├── 核心层（纯 C++17，无 IDF 依赖）
    │   vm_todo / vm_idea / vm_knowledge / vm_rrule / vm_service
    ├── IDF 适配层
    │   vm_clock / vm_web_server（HTTP + WebSocket）
    └── web/index.html（内嵌单文件前端）
```

## 快速开始

```bash
# 1. 安装 ESP-IDF v6.1
mkdir -p ~/esp && cd ~/esp
git clone -b v6.1 --depth 1 https://github.com/espressif/esp-idf.git
cd esp-idf && ./install.sh esp32s3 && source export.sh

# 2. 获取小智固件与本项目
cd ~/apps
git clone --depth 1 https://github.com/78/xiaozhi-esp32.git
git clone https://github.com/sunsky007007-tech/esp32-voice-memory.git chatbot

# 3. 一键集成
cd chatbot
python3 scripts/integrate_into_xiaozhi.py ~/apps/xiaozhi-esp32

# 4. 配置并编译（sdkconfig.board 内容见使用说明）
cd ~/apps/xiaozhi-esp32
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor
```

首次启动：连接设备热点 `Xiaozhi-XXXX` → 打开 `http://192.168.4.1` 配网 → 屏幕显示激活码 → 在 [xiaozhi.me](https://xiaozhi.me) 绑定设备 → 说「你好，小智」。

## 语音示例

| 你说 | 效果 |
|---|---|
| 明天下午三点提醒我去医院体检 | 创建待办 |
| 我这周还有哪些事没做 | 查询本周待办 |
| 体检那个事做完了 | 标记完成 |
| 记一下：想做一个墨水屏天气站 | 记录灵感 |
| 把天气站的想法排到周六上午 | 灵感转待办 |
| 记住：家里 WiFi 密码是 xxx | 写入知识库 |
| 今天还有什么安排 | 今日摘要 |

## 网页管理

设备联网后，同一 WiFi 下打开 **http://xiaozhi.local/**（mDNS 固定域名，与 IP 无关）：

- 概览：今日统计与近期日程
- 日历：按月查看待办
- 待办 / 灵感 / 知识：增删改查
- 数据导出：`GET /api/export`，备份：`POST /api/backup`

## 目录结构

```
├── components/voice_memory/   # 可复用组件（核心层 + IDF 适配层 + 前端）
├── integration/               # 板级集成文件、猫头像资源
├── scripts/                   # 集成脚本、头像生成、仿真测试
├── sim/                       # 主机仿真测试
└── docs/                      # 设计文档与使用说明
```

## 文档

- [设计文档](docs/design.md)：架构、数据模型、接口设计、运行机制
- [软件使用说明](docs/usage.md)：安装、烧录、配网、语音用法、FAQ

## 测试

```bash
./scripts/run_sim_tests.sh   # 170 项断言，无需硬件
```

## 已知限制

- 单色墨水屏，头像为黑白线条风格
- 200×200 屏幕空间有限，字幕最多 36 字（超出截断）
- 周期规则实现 RRULE 常用子集（未覆盖 `BYSETPOS` 等）
- 语音对话需在小智平台绑定设备；网页管理不依赖绑定

## License

MIT
