# ESP32 语音记忆助手 · 设计文档

## 1. 项目概述

在 **Waveshare ESP32-S3-ePaper-1.54 V2**（200×200 单色墨水屏、8MB Flash、8MB PSRAM）上，基于 [xiaozhi-esp32](https://github.com/78/xiaozhi-esp32) 固件，增加一套本地语音记忆助手：

- 语音记录**待办 / 日程 / 灵感 / 知识**，数据全部保存在设备 SD 卡
- 13 个 MCP 工具供大模型在对话中调用（创建、查询、完成、删除、转换等）
- 局域网 Web 管理端（日历、待办、灵感、知识、导出/备份）
- 墨水屏常驻猫头像 + 状态卡，表情随对话情绪变化
- 断网也能读写本地数据；联网后可与小智对话

设计原则：**核心逻辑与平台解耦**，可在 macOS 上跑单元测试，再通过 IDF 适配层落到真机。

## 2. 系统架构

```
┌─────────────────────────────────────────────────────────────┐
│                        xiaozhi-esp32 主固件                  │
│  语音链路 / 唤醒词 / MCP Server / LVGL 显示 / 板级驱动        │
│                                                             │
│  ┌───────────────────────────────────────────────────────┐  │
│  │ 板级集成层  integration/voice_memory_boot.cc           │  │
│  │ · SD 卡挂载（SDMMC 1-line）                            │  │
│  │ · 13 个 MCP 工具注册（self.todo.* / self.idea.* ...）  │  │
│  │ · 提醒任务（30s 轮询，提前 5 分钟提醒）                 │  │
│  │ · 墨水屏状态卡任务（60s 刷新）                          │  │
│  │ · 联网拿到 IP 后启动 Web 服务（端口 80）                │  │
│  └───────────────────────────┬───────────────────────────┘  │
│                              │                              │
│  ┌───────────────────────────▼───────────────────────────┐  │
│  │ 组件 components/voice_memory                          │  │
│  │  ┌─────────────────────────────────────────────────┐  │  │
│  │  │ 核心层（纯 C++17，无 IDF 依赖）                  │  │  │
│  │  │ vm_types / vm_json / vm_time / vm_util          │  │  │
│  │  │ vm_storage（接口）                              │  │  │
│  │  │ vm_todo（含 RRULE）/ vm_idea / vm_knowledge     │  │  │
│  │  │ vm_service（聚合、摘要、状态卡文案）             │  │  │
│  │  └─────────────────────────────────────────────────┘  │  │
│  │  ┌─────────────────────────────────────────────────┐  │  │
│  │  │ IDF 适配层                                       │  │  │
│  │  │ idf/vm_clock.cpp（SNTP 时间）                    │  │  │
│  │  │ idf/vm_web_server.cpp（HTTP + WebSocket）        │  │  │
│  │  │ web/index.html（内嵌前端，单文件）               │  │  │
│  │  └─────────────────────────────────────────────────┘  │  │
│  └───────────────────────────┬───────────────────────────┘  │
│                              │ FatFs                        │
│                     /sdcard/data/...                        │
└─────────────────────────────────────────────────────────────┘
```

### 2.1 分层职责

| 层 | 位置 | 职责 |
|---|---|---|
| 板级集成层 | [integration/voice_memory_boot.cc](../integration/voice_memory_boot.cc) | 挂载 SD、注册 MCP、启动 Web/提醒/显示任务 |
| 组件核心层 | `components/voice_memory/src/*.cpp` | 数据模型、持久化、RRULE、检索、摘要 |
| IDF 适配层 | `components/voice_memory/idf/*.cpp` | 时间、HTTP 服务、WebSocket 推送 |
| Web 前端 | `components/voice_memory/web/index.html` | 单文件管理界面，内嵌进固件 |
| 主机仿真 | `sim/` | 内存存储 + 170 项断言，验证核心逻辑 |

### 2.2 关键设计决策

1. **平台无关核心**：所有业务逻辑不依赖 ESP-IDF，`Storage`/`Clock`/`Web` 均为抽象接口，主机侧注入内存实现即可测试。
2. **SD 卡 JSON 存储**：人可读、易备份。按月份分文件，避免单文件无限增大。
3. **MCP 优先**：语音入口完全走 xiaozhi 的 MCP 工具调用，不修改语音链路。
4. **Web 服务延迟启动**：板级构造函数阶段启动 httpd 会触发 lwip 断言；且配网模式 80 端口已被占用。因此等到 STA 拿到 IP 后再启动，失败自动重试。
5. **小屏 UI 硬隔离**：200×200 上划分「状态栏 / 头像 / 字幕」三块，字幕区固定高度并裁剪，避免文字顶到头像。

## 3. 数据模型

### 3.1 实体

| 实体 | 字段（要点） |
|---|---|
| Todo | `id`、`title`、`dtstart`、`has_time`、`due_time`、`rrule`、`priority`、`description`、`tags`、`completed`、`source` |
| TodoInstance | 周期待办展开后的实例，带 `instance_id`、所属 `todo_id` |
| Idea | `id`、`content`、`category`、`tags`、`status`(active/archived/converted)、`created_at` |
| Knowledge | `id`、`title`、`content`、`category`、`sub_category`、`keywords`、`tags`、`importance`、`created_at` |

### 3.2 存储布局

```
/sdcard/
├── data/
│   ├── todos/
│   │   ├── 2026-12.json     # 当月待办（含展开所需的主记录）
│   │   └── recurring.json   # 周期待办模板
│   ├── ideas.json
│   └── knowledge.json
└── backup/
    └── 20261203-221500/     # 手动备份快照
```

### 3.3 周期规则（RRULE 子集）

支持常用字段：`FREQ=DAILY|WEEKLY|MONTHLY|YEARLY`、`INTERVAL`、`COUNT`、`UNTIL`、`BYDAY`。
实现见 [vm_rrule.cpp](../components/voice_memory/src/vm_rrule.cpp)，按需展开为实例，不落盘冗余数据。

## 4. 接口设计

### 4.1 MCP 工具（13 个）

| 工具 | 说明 |
|---|---|
| `self.todo.create` | 创建待办（必须有 `due_date`） |
| `self.todo.list` | 按日期/范围/状态/标签查询 |
| `self.todo.complete` | 完成（支持 id 或标题匹配） |
| `self.todo.update` | 修改时间、标题、优先级、RRULE 等 |
| `self.todo.delete` | 删除待办或某个实例 |
| `self.idea.create` | 记录灵感（无具体时间） |
| `self.idea.list` | 查询灵感 |
| `self.idea.convert` | 把灵感转成有时间的待办 |
| `self.knowledge.create` | 写入知识库 |
| `self.knowledge.search` | 关键词/分类检索 |
| `self.knowledge.update` | 更新知识条目 |
| `self.knowledge.delete` | 删除知识条目 |
| `self.query.summary` | 今日概览（待办统计 + 近期日程 + 灵感数） |

工具描述中明确了「没有具体日期就用 idea」等引导语，降低模型误用。

### 4.2 REST API

| 方法 | 路径 | 说明 |
|---|---|---|
| GET | `/` | Web 管理界面 |
| GET | `/api/status` | 今日摘要（同 summary，默认今天） |
| GET | `/api/summary?date=YYYY-MM-DD` | 指定日期摘要 |
| GET | `/api/calendar?month=YYYY-MM` | 月历数据 |
| GET/POST | `/api/todos` | 查询 / 创建待办 |
| GET/PUT/DELETE | `/api/todos/{id}` | 单条读取 / 更新 / 删除 |
| GET/POST | `/api/ideas` | 查询 / 创建灵感 |
| POST | `/api/convert` | 灵感转待办 |
| GET/POST | `/api/knowledge` | 查询 / 创建知识 |
| PUT/DELETE | `/api/knowledge/{id}` | 更新 / 删除知识 |
| GET | `/api/export` | 导出全部数据 JSON |
| POST | `/api/backup` | 在 SD 卡生成备份快照 |
| WS | `/ws` | 数据变更 / 到期提醒推送 |

响应统一为 `{"ok":true,"data":...}` 或 `{"ok":false,"error":"..."}`。

### 4.3 并发与资源

- httpd 任务栈 **16KB**（曾因 8KB 栈处理 cJSON 聚合接口崩溃，已修复）
- `max_open_sockets = 5`（受 LWIP 配置约束）
- 各 Manager 内部使用互斥锁保护文件读写
- WebSocket 广播使用 `httpd_ws_send_frame_async`，失效 fd 自动剔除

## 5. 运行机制

### 5.1 启动流程

```
上电 → 板级初始化 → InitializeLcdDisplay()
     → StartVoiceMemoryAssistant()
         ├─ 挂载 SD（SDMMC 1-line：CLK=39, CMD=41, D0=40）
         ├─ Service::Init()：建目录、加载数据
         ├─ 注册 13 个 MCP 工具
         ├─ 启动 ReminderTask（30s 轮询，提前 5 分钟提醒）
         ├─ 启动 EpaperTask（60s 刷新状态卡）
         └─ 注册网络事件：STA 拿到 IP → 启动 Web（80），失败重试
```

### 5.2 提醒流程

`ReminderTask` 每 30 秒查询未来 `VM_REMINDER_MINUTES`（默认 5 分钟）内到期的待办：

1. 设备空闲时通过 `SetChatMessage("system", ...)` 在墨水屏提示
2. 通过 WebSocket 推送 `reminder` 消息给网页
3. 已提醒记录去重，避免重复打扰

### 5.3 墨水屏布局（200×200）

```
y 0–26    状态栏：WiFi 图标（左）、电量（右）
y 26–102  猫头像（76×76），常驻显示
y 104–200 字幕区（固定高度 96px，最多约 4 行，超出裁剪）
```

- 官方居中机器人图标、顶部“正在初始化”状态栏均已隐藏
- 字幕超过 36 个字符自动截断并加「…」
- 头像三态：`neutral` 原图、`happy` 笑嘴、`sad` 撇嘴，由 `SetEmotion` 切换

### 5.4 头像资源生成

猫头像由 [scripts/gen_cat_face.py](../scripts/gen_cat_face.py) 从 PNG 生成三张 76×76 RGB565 图片（`integration/cat_face.h`），编译进固件，不依赖运行时解码。

## 6. 目录结构

```
chatbot/
├── components/voice_memory/    # 可复用组件（核心层 + IDF 适配层 + Web 前端）
├── integration/                # 板级集成文件（启动模块、猫头像资源）
├── scripts/
│   ├── integrate_into_xiaozhi.py  # 一键集成到 xiaozhi-esp32 源码树
│   ├── gen_cat_face.py            # 头像 PNG → LVGL 图片头文件
│   └── run_sim_tests.sh           # 主机侧仿真测试
├── sim/                        # 主机仿真（内存存储 + 断言）
└── docs/                       # 设计文档与使用说明
```

## 7. 已知限制

- 墨水屏为单色，头像只能是黑白线条风格
- 三块 UI 区域共用 200px 高度，字幕必须截断
- SD 卡使用 1-line 模式，容量识别正常但理论带宽有限
- 语音对话需要在小智平台绑定设备并联网；本地网页管理不依赖绑定
- 周期规则只实现 RRULE 常用子集，未覆盖 `BYSETPOS` 等高级字段
