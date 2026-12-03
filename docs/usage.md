# ESP32 语音记忆助手 · 软件使用说明

面向 **Waveshare ESP32-S3-ePaper-1.54 V2**（200×200 墨水屏、8MB Flash、8MB PSRAM）。

功能一览：

- 语音记待办、日程、灵感、知识（数据存 SD 卡）
- 局域网网页管理（日历 / 待办 / 灵感 / 知识）
- 墨水屏常驻猫头像 + 待办状态卡
- 断网可用，联网后可语音对话

---

## 1. 准备

| 项目 | 要求 |
|---|---|
| 硬件 | ESP32-S3 ePaper 1.54 V2 开发板 |
| 存储卡 | microSD，FAT32 格式（建议 ≤64GB） |
| 数据线 | 支持数据传输的 USB-C 线 |
| WiFi | 2.4GHz（设备不支持 5GHz） |
| 电脑 | macOS / Linux，已安装 Python 3 与 Git |

### 开关机

- **关机**：长按 **PWR** 约 2 秒，屏幕显示 `OFF`（电池供电时才真正断电；插着 USB 时芯片仍有电）
- **开机**：按住 **PWR** 约 1 秒后松开。固件已加保护：开机后 6 秒内忽略长按，避免“按住开机又立刻关机”
- **BOOT 键**不用于开关机：启动阶段按它进入配网，运行时用于唤醒/打断对话
- 墨水屏断电后保留最后一帧画面，判断是否开机请看屏幕是否刷新或听提示音

## 2. 安装 ESP-IDF

本项目在 **ESP-IDF v6.1** 上验证通过。

```bash
mkdir -p ~/esp && cd ~/esp
git clone -b v6.1 --depth 1 https://github.com/espressif/esp-idf.git
cd esp-idf
./install.sh esp32s3          # 安装 esp32s3 工具链
source export.sh              # 每个新终端都要执行
idf.py --version
```

## 3. 获取小智固件并集成

```bash
# 1) 克隆小智固件
cd ~/apps
git clone --depth 1 https://github.com/78/xiaozhi-esp32.git

# 2) 克隆本项目
git clone https://github.com/<your-name>/esp32-voice-memory.git chatbot

# 3) 一键集成（复制组件、启动文件、修改板级构造函数与依赖）
cd chatbot
python3 scripts/integrate_into_xiaozhi.py ~/apps/xiaozhi-esp32
```

集成脚本会：

1. 复制 `components/voice_memory` 到小智源码树
2. 复制 `voice_memory_boot.cc/.h` 和 `cat_face.h` 到板级目录
3. 在板级构造函数里追加 `StartVoiceMemoryAssistant()`
4. 在 `main/CMakeLists.txt` 增加 `voice_memory` 依赖，并开启 `CONFIG_HTTPD_WS_SUPPORT`

> 脚本可重复执行，不会重复插入。

## 4. 配置、编译、烧录

### 4.1 生成配置

```bash
cd ~/apps/xiaozhi-esp32

cat > sdkconfig.board <<'EOF'
CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_ePaper_1_54_v2=y
CONFIG_ESPTOOLPY_FLASHSIZE_8MB=y
CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions/v2/8m.csv"
CONFIG_USE_MULTILINE_CHAT_MESSAGE=y
CONFIG_LANGUAGE_ZH_CN=y
CONFIG_LANGUAGE_EN_US=n
CONFIG_WAKE_WORD_DISABLED=n
CONFIG_USE_ESP_WAKE_WORD=n
CONFIG_USE_AFE_WAKE_WORD=y
CONFIG_USE_CUSTOM_WAKE_WORD=n
CONFIG_SR_WN_WN9_NIHAOXIAOZHI_TTS=y
EOF

idf.py set-target esp32s3
idf.py menuconfig
```

`menuconfig` 里确认：

- `Component config → Voice Memory Assistant`：SD 引脚（CLK=39、CMD=41、D0=40）、Web 端口 80、mDNS 域名（默认 `xiaozhi`）、提醒提前 5 分钟
- `Partition Table` 使用 `partitions/v2/8m.csv`

### 4.2 编译与烧录

```bash
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor
```

| 平台 | 串口示例 |
|---|---|
| macOS | `/dev/cu.usbmodem21401` |
| Linux | `/dev/ttyACM0` |
| Windows | `COM5` |

> 镜像约 2.8MB，App 分区剩余约 7%。如提示空间不足，先删掉 `sdkconfig` 重新 `set-target`。

### 4.3 期望的启动日志

```
VOICE_MEMORY: SD 卡挂载成功: /sdcard
VOICE_MEMORY: 语音记忆助手已启动 (SD=1)
MCP: ... tools registered
VM_WEB: web server started on port 80
```

## 5. 首次配网与激活

1. 设备首次启动会开热点 `Xiaozhi-XXXX`，手机连接后打开 `http://192.168.4.1`
2. 选择家里的 2.4GHz WiFi 并输入密码，设备重启并联网
3. 屏幕显示 `Activation / xiaozhi.me / 016312`（激活码以实际为准）
4. 打开 [https://xiaozhi.me](https://xiaozhi.me) 登录，添加设备并输入激活码
5. 绑定完成后即可语音唤醒：**「你好，小智」**

> 不绑定也能用网页管理数据，只是不能语音对话。

### 已保存的 WiFi

设备最多保留 **5 个**配网成功过的 WiFi（新的在前，超出自动删除最旧的）。之后可以直接语音切换：

- 「切换到 WiFi iPhone sunsky」→ 调用 `self.wifi.switch`
- 「你都记得哪些 WiFi」→ 调用 `self.wifi.list`
- 目标网络必须在之前配网时保存过；未保存会提示可选网络列表
- 切换成功后设备自动重新连接并恢复网页/对话服务

## 6. 语音使用示例

| 你说 | 工具调用 |
|---|---|
| 「明天下午三点提醒我去医院体检」 | `self.todo.create` |
| 「我这周还有哪些事没做」 | `self.todo.list` |
| 「体检那个事做完了」 | `self.todo.complete` |
| 「把体检改到周五上午十点」 | `self.todo.update` |
| 「记一下：想做一个墨水屏天气站」 | `self.idea.create` |
| 「把天气站的想法排到周六上午」 | `self.idea.convert` |
| 「记住：家里 WiFi 密码是 xxx」 | `self.knowledge.create` |
| 「我上次记的 WiFi 密码是什么」 | `self.knowledge.search` |
| 「今天还有什么安排」 | `self.query.summary` |
| 「重新配网 / 换个 WiFi」 | `self.wifi.reconfigure`（进入配网热点，不重启） |
| 「切换到 WiFi iPhone sunsky」 | `self.wifi.switch`（在已保存网络中切换） |
| 「你记得哪些 WiFi」 | `self.wifi.list` |

提示：

- 没有具体日期的事情会引导存成「灵感」，而不是待办
- 周期事件可说「每周一三五早上八点跑步」，会存成 RRULE

## 7. 网页管理

设备联网后，在同一 WiFi 下打开：

```
http://xiaozhi.local/          # 固定域名（推荐，与 IP 无关）
http://<设备IP>/               # 备用
```

设备会通过 mDNS 广播固定域名，换网络、IP 变化都不影响访问。域名可在 menuconfig 的 `VM_MDNS_HOSTNAME` 修改（默认 `xiaozhi`）。

> 部分 Android 浏览器不支持 `.local` 域名，此时仍可用 IP；建议在路由器上给设备 MAC 做 DHCP 保留，IP 也会固定。

设备 IP 可从串口日志或路由器后台查看（例如 `192.168.3.180`）。

### 页面功能

- **概览**：今日待办统计、近期日程、灵感数
- **日历**：按月查看每天待办
- **待办**：新建、完成、编辑、删除（支持周期规则）
- **灵感**：记录想法，一键转待办
- **知识**：录入、搜索、编辑、删除

页面通过 WebSocket `/ws` 实时接收数据变更与到期提醒。

### 常用接口示例

```bash
# 今日摘要
curl http://192.168.3.180/api/status

# 本周待办
curl "http://192.168.3.180/api/todos?range=week&status=pending"

# 新建待办
curl -X POST http://192.168.3.180/api/todos \
  -H 'Content-Type: application/json' \
  -d '{"title":"买牛奶","due_date":"2026-12-04","due_time":"18:00"}'

# 导出全部数据
curl http://192.168.3.180/api/export -o memory.json

# 在 SD 卡生成备份快照
curl -X POST http://192.168.3.180/api/backup
```

## 8. 墨水屏说明

```
WiFi                    电量
        ╭────────╮
        │  猫头像  │   常驻显示，随情绪切换嘴型
        ╰────────╯
   12-03 周三
   待办 3 / 完成 1
   □ 14:30 体检
```

- 空闲时每 60 秒刷新状态卡（最多 2 条待办）
- 对话时底部显示字幕，最多 36 字，超出显示「…」
- 表情：平常原图、开心笑嘴、不开心撇嘴

## 9. 数据备份与恢复

- 网页「导出」或 `GET /api/export`：得到完整 JSON
- `POST /api/backup`：在 SD 卡生成 `backup/<时间戳>/` 快照
- 直接读卡：`/sdcard/data/todos/YYYY-MM.json`、`ideas.json`、`knowledge.json`

恢复时把备份文件放回 `/sdcard/data/` 对应位置，重启设备即可。

## 10. 常见问题

| 现象 | 原因 / 解决 |
|---|---|
| 网页打不开 | 设备未联网或 IP 变了；优先试固定域名 `http://xiaozhi.local/`，再看串口日志中的 IP |
| 打开网页设备重启 | 旧版本 httpd 栈 8KB 溢出，已修（现为 16KB），请更新固件 |
| 说「你好小智」没反应 | 未开启唤醒词配置；检查 `CONFIG_USE_AFE_WAKE_WORD=y` 与 `CONFIG_SR_WN_WN9_NIHAOXIAOZHI_TTS=y` |
| 唤醒后提示激活 | 去 xiaozhi.me 输入屏幕上的激活码 |
| 文字和头像重叠 | 已通过固定字幕区高度 + 隐藏顶部状态文字修复，请更新固件 |
| 说「重新配网」后设备重启、没进配网 | 记忆助手网页占用了 80 端口，配网门户启动失败。已修复：进入配网前自动停止网页服务，并提供 `self.wifi.reconfigure` 工具 |
| SD 卡挂载失败 | 确认 FAT32、卡已插紧；日志会打印 `sdmmc_card_print_info` |
| 长按 PWR 没反应 / 开机后又关机 | 开机请按住 PWR 约 1 秒后松开；按住超 2 秒会触发长按关机（已加开机 6 秒保护）。插着 USB 时长按关机不会真正断电，需用电池 |
| 提示 App 分区不足 | 确认 8MB Flash + `partitions/v2/8m.csv`，清理 sdkconfig 后重配 |
| 中文显示为方框 | 确认 `CONFIG_LANGUAGE_ZH_CN=y` |

## 11. 二次开发

### 换头像

```bash
python3 scripts/gen_cat_face.py <你的头像.png>   # 生成 integration/cat_face.h
python3 scripts/integrate_into_xiaozhi.py ~/apps/xiaozhi-esp32
cd ~/apps/xiaozhi-esp32 && idf.py build flash
```

脚本会自动生成 `neutral / happy / sad` 三张 76×76 图片（只改嘴型）。

### 主机侧测试核心逻辑

```bash
./scripts/run_sim_tests.sh     # 170 项断言，无需硬件
```

### 修改默认行为

| 需求 | 修改位置 |
|---|---|
| SD 引脚 / 挂载点 / Web 端口 | `idf.py menuconfig` → Voice Memory Assistant |
| 提醒提前量 | `CONFIG_VM_REMINDER_MINUTES`（默认 5 分钟） |
| 状态卡条数 / 文案 | `components/voice_memory/src/vm_service.cpp` 的 `StatusCardText` |
| 小屏布局 / 字幕截断 | 板级 `custom_lcd_display.cc` |
