// 语音记忆助手：SD 卡挂载 + MCP 工具 + Web 管理 + 墨水屏状态卡 + 到期提醒
// 该文件放在 main/boards/waveshare/esp32-s3-epaper-1.54/ 下，由板级 GLOB 自动编译。

#include <driver/sdmmc_host.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_random.h>
#include <esp_vfs_fat.h>
#include <esp_wifi.h>
#include <sdmmc_cmd.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "application.h"
#include "board.h"
#include "cJSON.h"
#include "device_state.h"
#include "display.h"
#include "mcp_server.h"
#include "ssid_manager.h"
#include "wifi_manager.h"
#include "vm_clock.h"
#include "vm_idea.h"
#include "vm_json.h"
#include "vm_knowledge.h"
#include "vm_mdns.h"
#include "vm_service.h"
#include "vm_storage.h"
#include "vm_todo.h"
#include "vm_util.h"
#include "vm_web_server.h"
#include "voice_memory_boot.h"
#include "wifi_board.h"

#define TAG "VOICE_MEMORY"

// 小智进入配网模式前会调用该弱符号：此时必须释放 80 端口，
// 否则配网门户 httpd_start 失败会触发 ESP_ERROR_CHECK 断言重启。
extern "C" void BoardOnWifiConfigModeEnter() {
    if (vm::WebServerRunning()) {
        vm::StopWebServer();
        ESP_LOGI(TAG, "进入配网模式：已停止网页服务，释放 80 端口");
    }
}

namespace {

vm::PosixStorage g_storage;
vm::SystemClock g_clock;
vm::Service* g_service = nullptr;

// 定义在后文，WebServerTask 需要提前引用
void TrimSavedWifi();

std::string JsonText(cJSON* value) {
    if (value == nullptr) {
        return "{}";
    }
    std::string text = vm::PrintJson(value);
    cJSON_Delete(value);
    return text;
}

std::string ResultMessage(const std::string& message, const std::string& id = "") {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    if (!id.empty()) {
        cJSON_AddStringToObject(root, "id", id.c_str());
    }
    cJSON_AddStringToObject(root, "message", message.c_str());
    return JsonText(root);
}

bool ResolveTodo(vm::Service& service, const std::string& id, const std::string& title,
                 vm::Todo& out, std::string& error) {
    if (!id.empty()) {
        return service.todos().Get(id, out, error);
    }
    if (vm::Trim(title).empty()) {
        error = "请提供待办的 id 或 title";
        return false;
    }
    vm::TodoQuery query;
    query.range = "month";
    query.status = "pending";
    query.limit = 200;
    std::vector<vm::Todo> items;
    if (!service.todos().List(query, items, error)) {
        return false;
    }
    for (const auto& item : items) {
        if (item.title == title) {
            out = item;
            return true;
        }
    }
    for (const auto& item : items) {
        if (vm::ContainsNoCase(item.title, title) || vm::ContainsNoCase(title, item.title)) {
            out = item;
            return true;
        }
    }
    error = "没有找到标题匹配的待办: " + title;
    return false;
}

ToolResult TodoCreateTool(const PropertyList& props) {
    vm::TodoDraft draft;
    draft.title = props["title"].value<std::string>();
    draft.due_date = props["due_date"].value<std::string>();
    draft.due_time = props["due_time"].value<std::string>();
    draft.rrule = props["rrule"].value<std::string>();
    draft.priority = props["priority"].value<std::string>();
    draft.description = props["description"].value<std::string>();
    draft.tags = props["tags"].value<std::string>();
    draft.source = "voice";
    if (draft.due_date.empty()) {
        return std::unexpected(
            "due_date is required (YYYY-MM-DD). If the user has no concrete date, use "
            "self.idea.create instead.");
    }
    vm::Todo todo;
    std::string error;
    if (!g_service->todos().Create(draft, todo, error)) {
        return std::unexpected(error);
    }
    vm::NotifyWebDataChanged("todo");

    vm::DateTime start;
    vm::ParseIso(todo.dtstart, start);
    cJSON* root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "id", todo.id.c_str());
    cJSON_AddStringToObject(root, "title", todo.title.c_str());
    cJSON_AddStringToObject(root, "due_date", vm::FormatDate(start).c_str());
    cJSON_AddStringToObject(root, "due_time",
                            todo.has_time ? vm::FormatTime(start).c_str() : "");
    cJSON_AddStringToObject(root, "message", "待办已创建");
    return JsonText(root);
}

ToolResult TodoListTool(const PropertyList& props) {
    vm::TodoQuery query;
    query.date = props["date"].value<std::string>();
    query.range = props["range"].value<std::string>();
    query.status = props["status"].value<std::string>();
    query.tag = props["tag"].value<std::string>();
    query.limit = props["limit"].value<int>();
    std::vector<vm::Todo> items;
    std::string error;
    if (!g_service->todos().List(query, items, error)) {
        return std::unexpected(error);
    }
    return vm::TodoListToJson(items);
}

ToolResult TodoCompleteTool(const PropertyList& props) {
    vm::Todo todo;
    std::string error;
    if (!ResolveTodo(*g_service, props["id"].value<std::string>(),
                     props["title"].value<std::string>(), todo, error)) {
        return std::unexpected(error);
    }
    std::string target = todo.is_instance ? todo.instance_id : todo.id;
    if (!g_service->todos().SetCompleted(target, true, todo, error)) {
        return std::unexpected(error);
    }
    vm::NotifyWebDataChanged("todo");
    return ResultMessage("已完成：" + todo.title, target);
}

ToolResult TodoDeleteTool(const PropertyList& props) {
    vm::Todo todo;
    std::string error;
    if (!ResolveTodo(*g_service, props["id"].value<std::string>(),
                     props["title"].value<std::string>(), todo, error)) {
        return std::unexpected(error);
    }
    std::string target = todo.is_instance ? todo.instance_id : todo.id;
    if (!g_service->todos().Delete(target, error)) {
        return std::unexpected(error);
    }
    vm::NotifyWebDataChanged("todo");
    return ResultMessage("已删除：" + todo.title, target);
}

ToolResult TodoUpdateTool(const PropertyList& props) {
    vm::Todo todo;
    std::string error;
    if (!ResolveTodo(*g_service, props["id"].value<std::string>(),
                     props["title"].value<std::string>(), todo, error)) {
        return std::unexpected(error);
    }
    std::string target = todo.is_instance ? todo.instance_id : todo.id;
    vm::TodoDraft patch;
    patch.title = props["new_title"].value<std::string>();
    patch.due_date = props["due_date"].value<std::string>();
    patch.due_time = props["due_time"].value<std::string>();
    patch.rrule = props["rrule"].value<std::string>();
    patch.priority = props["priority"].value<std::string>();
    patch.description = props["description"].value<std::string>();
    patch.tags = props["tags"].value<std::string>();
    if (!g_service->todos().Update(target, patch, todo, error)) {
        return std::unexpected(error);
    }
    vm::NotifyWebDataChanged("todo");
    return ResultMessage("待办已更新：" + todo.title, target);
}

ToolResult IdeaCreateTool(const PropertyList& props) {
    vm::Idea idea;
    std::string error;
    if (!g_service->ideas().Create(props["content"].value<std::string>(),
                                   props["category"].value<std::string>(),
                                   props["tags"].value<std::string>(), idea, error)) {
        return std::unexpected(error);
    }
    vm::NotifyWebDataChanged("idea");
    return ResultMessage("想法已记录：" + idea.content, idea.id);
}

ToolResult IdeaListTool(const PropertyList& props) {
    std::vector<vm::Idea> items;
    std::string error;
    if (!g_service->ideas().List(props["category"].value<std::string>(), "active",
                                 props["limit"].value<int>(), items, error)) {
        return std::unexpected(error);
    }
    return vm::IdeaListToJson(items);
}

ToolResult IdeaConvertTool(const PropertyList& props) {
    vm::TodoDraft schedule;
    schedule.due_date = props["due_date"].value<std::string>();
    schedule.due_time = props["due_time"].value<std::string>();
    schedule.rrule = props["rrule"].value<std::string>();
    schedule.priority = props["priority"].value<std::string>();
    if (schedule.due_date.empty()) {
        return std::unexpected("due_date is required (YYYY-MM-DD)");
    }
    vm::Todo todo;
    std::string error;
    if (!g_service->ideas().Convert(props["idea_id"].value<std::string>(), schedule,
                                    g_service->todos(), todo, error)) {
        return std::unexpected(error);
    }
    vm::NotifyWebDataChanged("idea");
    vm::NotifyWebDataChanged("todo");
    return ResultMessage("想法已转为待办：" + todo.title, todo.id);
}

ToolResult KnowledgeCreateTool(const PropertyList& props) {
    vm::KnowledgeDraft draft;
    draft.title = props["title"].value<std::string>();
    draft.content = props["content"].value<std::string>();
    draft.category = props["category"].value<std::string>();
    draft.sub_category = props["sub_category"].value<std::string>();
    draft.keywords = props["keywords"].value<std::string>();
    draft.tags = props["tags"].value<std::string>();
    draft.importance = props["importance"].value<int>();
    vm::Knowledge item;
    std::string error;
    if (!g_service->knowledge().Create(draft, item, error)) {
        return std::unexpected(error);
    }
    vm::NotifyWebDataChanged("knowledge");
    return ResultMessage("已记住：" + item.title, item.id);
}

ToolResult KnowledgeSearchTool(const PropertyList& props) {
    std::vector<vm::Knowledge> items;
    std::string error;
    if (!g_service->knowledge().Search(props["query"].value<std::string>(),
                                       props["category"].value<std::string>(),
                                       props["limit"].value<int>(), items, error)) {
        return std::unexpected(error);
    }
    return vm::KnowledgeListToJson(items);
}

ToolResult KnowledgeUpdateTool(const PropertyList& props) {
    vm::KnowledgeDraft patch;
    patch.title = props["title"].value<std::string>();
    patch.content = props["content"].value<std::string>();
    patch.category = props["category"].value<std::string>();
    patch.sub_category = props["sub_category"].value<std::string>();
    patch.keywords = props["keywords"].value<std::string>();
    patch.tags = props["tags"].value<std::string>();
    patch.importance = props["importance"].value<int>();
    vm::Knowledge item;
    std::string error;
    if (!g_service->knowledge().Update(props["id"].value<std::string>(), patch, item, error)) {
        return std::unexpected(error);
    }
    vm::NotifyWebDataChanged("knowledge");
    return ResultMessage("知识已更新：" + item.title, item.id);
}

ToolResult KnowledgeDeleteTool(const PropertyList& props) {
    std::string error;
    std::string id = props["id"].value<std::string>();
    if (!g_service->knowledge().Delete(id, error)) {
        return std::unexpected(error);
    }
    vm::NotifyWebDataChanged("knowledge");
    return ResultMessage("知识已删除", id);
}

ToolResult SummaryTool(const PropertyList& props) {
    std::string error;
    std::string summary = g_service->SummaryJson(props["date"].value<std::string>(), error);
    if (!error.empty()) {
        return std::unexpected(error);
    }
    return summary;
}

void RegisterTools(vm::Service& service) {
    auto& mcp = McpServer::GetInstance();

    mcp.AddTool(
        "self.todo.create",
        "Create a scheduled todo. Use when the user mentions tasks, reminders, appointments or "
        "things to do at a specific time. due_date is required in YYYY-MM-DD. due_time is optional "
        "HH:MM; omit it for an all-day todo. For recurring tasks pass rrule in iCalendar format, "
        "e.g. FREQ=WEEKLY;BYDAY=WE (every Wednesday), FREQ=DAILY, FREQ=MONTHLY;BYMONTHDAY=1, "
        "FREQ=WEEKLY;INTERVAL=2. Examples: '明天下午3点开会' -> due_date=<tomorrow>, due_time=15:00; "
        "'每周三健身' -> rrule=FREQ=WEEKLY;BYDAY=WE.",
        PropertyList({Property("title", kPropertyTypeString),
                      Property("due_date", kPropertyTypeString),
                      Property("due_time", kPropertyTypeString, std::string("")),
                      Property("rrule", kPropertyTypeString, std::string("")),
                      Property("priority", kPropertyTypeString, std::string("")),
                      Property("description", kPropertyTypeString, std::string("")),
                      Property("tags", kPropertyTypeString, std::string(""))}),
        TodoCreateTool);

    mcp.AddTool(
        "self.todo.list",
        "List todos. Use when the user asks what to do, today's tasks, schedule, upcoming items "
        "or reminders. range can be today / tomorrow / week / month; date is YYYY-MM-DD; status is "
        "pending / completed / all (default pending).",
        PropertyList({Property("date", kPropertyTypeString, std::string("")),
                      Property("range", kPropertyTypeString, std::string("")),
                      Property("status", kPropertyTypeString, std::string("")),
                      Property("tag", kPropertyTypeString, std::string("")),
                      Property("limit", kPropertyTypeInteger, 50)}),
        TodoListTool);

    mcp.AddTool(
        "self.todo.complete",
        "Mark a todo as completed. Use when the user says they finished something. Provide id, or "
        "title to match by name.",
        PropertyList({Property("id", kPropertyTypeString, std::string("")),
                      Property("title", kPropertyTypeString, std::string(""))}),
        TodoCompleteTool);

    mcp.AddTool(
        "self.todo.delete",
        "Delete or cancel a todo. Use when the user wants to remove a task or reminder. Provide id "
        "or title.",
        PropertyList({Property("id", kPropertyTypeString, std::string("")),
                      Property("title", kPropertyTypeString, std::string(""))}),
        TodoDeleteTool);

    mcp.AddTool(
        "self.todo.update",
        "Update an existing todo: rename, change date/time, priority, tags, description or "
        "recurrence. Provide id or title to locate it; empty fields are left unchanged. To remove "
        "the time (make all-day) pass due_time '-'; to stop recurrence pass rrule 'none'.",
        PropertyList({Property("id", kPropertyTypeString, std::string("")),
                      Property("title", kPropertyTypeString, std::string("")),
                      Property("new_title", kPropertyTypeString, std::string("")),
                      Property("due_date", kPropertyTypeString, std::string("")),
                      Property("due_time", kPropertyTypeString, std::string("")),
                      Property("rrule", kPropertyTypeString, std::string("")),
                      Property("priority", kPropertyTypeString, std::string("")),
                      Property("description", kPropertyTypeString, std::string("")),
                      Property("tags", kPropertyTypeString, std::string(""))}),
        TodoUpdateTool);

    mcp.AddTool(
        "self.idea.create",
        "Save an idea, wish or thought that has no concrete schedule. Use for 'I want to learn / "
        "buy / visit / try ...' without a specific time.",
        PropertyList({Property("content", kPropertyTypeString),
                      Property("category", kPropertyTypeString, std::string("")),
                      Property("tags", kPropertyTypeString, std::string(""))}),
        IdeaCreateTool);

    mcp.AddTool(
        "self.idea.list",
        "List saved ideas. Use when the user asks about their ideas, wishes or things they wanted "
        "to do before.",
        PropertyList({Property("category", kPropertyTypeString, std::string("")),
                      Property("limit", kPropertyTypeInteger, 20)}),
        IdeaListTool);

    mcp.AddTool(
        "self.idea.convert",
        "Convert a saved idea into a scheduled todo. Use when the user decides to act on an idea "
        "and gives a date/time.",
        PropertyList({Property("idea_id", kPropertyTypeString),
                      Property("due_date", kPropertyTypeString),
                      Property("due_time", kPropertyTypeString, std::string("")),
                      Property("rrule", kPropertyTypeString, std::string("")),
                      Property("priority", kPropertyTypeString, std::string(""))}),
        IdeaConvertTool);

    mcp.AddTool(
        "self.knowledge.create",
        "Save personal knowledge, a memo, a fact or a preference the user wants to remember. Use "
        "when the user says 'remember that...', 'note that...', or shares facts about people, "
        "recipes, prescriptions, poems or important info. Keywords should include the names and "
        "terms a future question might use.",
        PropertyList({Property("title", kPropertyTypeString),
                      Property("content", kPropertyTypeString),
                      Property("category", kPropertyTypeString, std::string("")),
                      Property("sub_category", kPropertyTypeString, std::string("")),
                      Property("keywords", kPropertyTypeString, std::string("")),
                      Property("tags", kPropertyTypeString, std::string("")),
                      Property("importance", kPropertyTypeInteger, 3, 1, 5)}),
        KnowledgeCreateTool);

    mcp.AddTool(
        "self.knowledge.search",
        "Search the user's personal knowledge base. Use when the user asks about something they "
        "told you to remember, facts about people, recipes, prescriptions or memos. Only search "
        "local knowledge; answer general world knowledge directly without this tool.",
        PropertyList({Property("query", kPropertyTypeString),
                      Property("category", kPropertyTypeString, std::string("")),
                      Property("limit", kPropertyTypeInteger, 8)}),
        KnowledgeSearchTool);

    mcp.AddTool(
        "self.knowledge.update",
        "Update a saved knowledge entry. Provide id; empty fields are left unchanged.",
        PropertyList({Property("id", kPropertyTypeString),
                      Property("title", kPropertyTypeString, std::string("")),
                      Property("content", kPropertyTypeString, std::string("")),
                      Property("category", kPropertyTypeString, std::string("")),
                      Property("sub_category", kPropertyTypeString, std::string("")),
                      Property("keywords", kPropertyTypeString, std::string("")),
                      Property("tags", kPropertyTypeString, std::string("")),
                      Property("importance", kPropertyTypeInteger, 0, 0, 5)}),
        KnowledgeUpdateTool);

    mcp.AddTool(
        "self.knowledge.delete",
        "Delete a saved knowledge entry by id.",
        PropertyList({Property("id", kPropertyTypeString)}),
        KnowledgeDeleteTool);

    mcp.AddTool(
        "self.query.summary",
        "Get a daily overview: pending and completed todo counts, active ideas and knowledge "
        "count, plus upcoming items. Use for a morning briefing or 'what's my day like'.",
        PropertyList({Property("date", kPropertyTypeString, std::string(""))}),
        SummaryTool);

    (void)service;
}

bool MountSdCard() {
    esp_vfs_fat_sdmmc_mount_config_t mount_config = {};
    mount_config.format_if_mount_failed = false;
    mount_config.max_files = 8;
    mount_config.allocation_unit_size = 16 * 1024;

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.flags = SDMMC_HOST_FLAG_1BIT;
    host.slot = SDMMC_HOST_SLOT_1;

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1;
    slot.clk = (gpio_num_t)CONFIG_VM_SD_CLK_GPIO;
    slot.cmd = (gpio_num_t)CONFIG_VM_SD_CMD_GPIO;
    slot.d0 = (gpio_num_t)CONFIG_VM_SD_D0_GPIO;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    sdmmc_card_t* card = nullptr;
    esp_err_t err = esp_vfs_fat_sdmmc_mount(CONFIG_VM_MOUNT_POINT, &host, &slot, &mount_config,
                                            &card);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SD 卡挂载失败: %s", esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(TAG, "SD 卡挂载成功: %s", CONFIG_VM_MOUNT_POINT);
    sdmmc_card_print_info(stdout, card);
    return true;
}

#if CONFIG_VM_ENABLE_EPAPER
void EpaperTask(void* arg) {
    auto* service = static_cast<vm::Service*>(arg);
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(60000));
        auto& app = Application::GetInstance();
        if (app.GetDeviceState() != kDeviceStateIdle) {
            continue;
        }
        std::string text = service->StatusCardText("");
        app.Schedule([text]() {
            auto* display = Board::GetInstance().GetDisplay();
            if (display != nullptr) {
                display->SetChatMessage("system", text.c_str());
            }
        });
    }
}
#endif

#if CONFIG_VM_ENABLE_WEB
// httpd 依赖 lwip/tcpip，必须等 STA 联网拿到 IP 后再启动：
// 板级构造函数阶段调用会触发 tcpip "Invalid mbox" 断言；
// 配网 AP 模式下 192.168.4.1 的 80 端口已被 xiaozhi 配网页面占用。
bool StaReady() {
    esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (netif == nullptr) {
        return false;
    }
    esp_netif_ip_info_t info = {};
    return esp_netif_get_ip_info(netif, &info) == ESP_OK && info.ip.addr != 0;
}

void WebServerTask(void* arg) {
    auto* service = static_cast<vm::Service*>(arg);
    bool mdns_started = false;
    while (true) {
        // 配网期间 80 端口必须留给小智配网门户，绝不能再抢
        bool config_mode = static_cast<WifiBoard&>(Board::GetInstance()).IsInWifiConfigMode();
        if (config_mode) {
            if (vm::WebServerRunning()) {
                vm::StopWebServer();
                ESP_LOGI(TAG, "配网模式中：已停止网页服务");
            }
        } else if (StaReady()) {
            // 固定域名访问：http://xiaozhi.local/ ，与网络分配的 IP 无关
            if (!mdns_started) {
                mdns_started = vm::StartMdns(CONFIG_VM_MDNS_HOSTNAME, CONFIG_VM_WEB_PORT);
            }
            if (!vm::WebServerRunning()) {
                if (vm::StartWebServer(*service, CONFIG_VM_WEB_PORT)) {
                    ESP_LOGI(TAG, "记忆助手网页已启动（端口 %d）", CONFIG_VM_WEB_PORT);
                }
            }
        }
        // 保底：任何时候都最多保留 5 个已保存 WiFi
        TrimSavedWifi();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
#endif

void ReminderTask(void* arg) {
    auto* service = static_cast<vm::Service*>(arg);
    std::set<std::string> notified;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(30000));
        if (notified.size() > 200) {
            notified.clear();
        }
        std::vector<vm::Todo> items;
        std::string error;
        if (!service->todos().Upcoming(CONFIG_VM_REMINDER_MINUTES, items, error)) {
            continue;
        }
        for (const auto& item : items) {
            std::string key = (item.is_instance ? item.instance_id : item.id) + "@" + item.dtstart;
            if (notified.count(key) != 0) {
                continue;
            }
            notified.insert(key);
            vm::NotifyWebReminder(item);
            std::string message = item.title;
            Application::GetInstance().Schedule([message]() {
                Application::GetInstance().Alert("记忆提醒", message.c_str());
            });
            ESP_LOGI(TAG, "提醒: %s", item.title.c_str());
        }
    }
}

// ---------------- 已保存 WiFi 的语音切换 ----------------

constexpr size_t kMaxSavedWifi = 5;

// 只保留最近保存的 5 个 WiFi（SsidManager 的新条目插在列表头部）
void TrimSavedWifi() {
    auto& manager = SsidManager::GetInstance();
    while (manager.GetSsidList().size() > kMaxSavedWifi) {
        manager.RemoveSsid((int)manager.GetSsidList().size() - 1);
    }
}

std::string SavedWifiNamesText() {
    std::string names;
    for (const auto& item : SsidManager::GetInstance().GetSsidList()) {
        if (!names.empty()) {
            names += "、";
        }
        names += item.ssid;
    }
    return names;
}

ToolResult WifiListTool(const PropertyList& props) {
    cJSON* list = cJSON_CreateArray();
    for (const auto& item : SsidManager::GetInstance().GetSsidList()) {
        cJSON_AddItemToArray(list, cJSON_CreateString(item.ssid.c_str()));
    }
    cJSON* wrapper = cJSON_CreateObject();
    cJSON_AddBoolToObject(wrapper, "ok", true);
    cJSON_AddItemToObject(wrapper, "networks", list);
    cJSON_AddNumberToObject(wrapper, "count", cJSON_GetArraySize(list));
    std::string text = vm::PrintJson(wrapper);
    cJSON_Delete(wrapper);
    return text;
}

ToolResult WifiSwitchTool(const PropertyList& props) {
    std::string wanted = vm::Trim(props["ssid"].value<std::string>());
    if (wanted.empty()) {
        return std::unexpected("请提供要切换的 WiFi 名称");
    }

    auto& manager = SsidManager::GetInstance();
    const auto& list = manager.GetSsidList();
    int index = -1;
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i].ssid == wanted) {
            index = (int)i;
            break;
        }
    }
    if (index < 0) {
        for (size_t i = 0; i < list.size(); ++i) {
            if (vm::ContainsNoCase(list[i].ssid, wanted) ||
                vm::ContainsNoCase(wanted, list[i].ssid)) {
                index = (int)i;
                break;
            }
        }
    }
    if (index < 0) {
        return std::unexpected("没有保存过这个 WiFi：" + wanted + "。已保存的网络：" +
                               SavedWifiNamesText());
    }

    std::string ssid = list[index].ssid;
    std::string password = list[index].password;
    manager.SetDefaultSsid(index);  // 目标网络提到首位，下次开机优先尝试

    wifi_config_t config = {};
    std::strncpy(reinterpret_cast<char*>(config.sta.ssid), ssid.c_str(),
                 sizeof(config.sta.ssid) - 1);
    std::strncpy(reinterpret_cast<char*>(config.sta.password), password.c_str(),
                 sizeof(config.sta.password) - 1);

    if (WifiManager::GetInstance().IsConfigMode()) {
        WifiManager::GetInstance().StopConfigAp();
    }
    esp_wifi_disconnect();
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &config);
    if (err != ESP_OK) {
        return std::unexpected(std::string("设置 WiFi 失败: ") + esp_err_to_name(err));
    }
    err = esp_wifi_connect();
    if (err != ESP_OK && err != ESP_ERR_WIFI_CONN) {
        return std::unexpected(std::string("连接失败: ") + esp_err_to_name(err));
    }
    ESP_LOGI(TAG, "语音切换 WiFi: %s", ssid.c_str());
    return "正在切换到 WiFi: " + ssid + "，请稍候";
}

}  // namespace

void RegisterWifiSwitchTools() {
    TrimSavedWifi();
    auto& mcp = McpServer::GetInstance();
    mcp.AddTool(
        "self.wifi.list",
        "List Wi-Fi networks saved on this device (at most 5). Use when the user asks which "
        "Wi-Fi networks are remembered or wants to pick one to switch to.",
        PropertyList(), WifiListTool);
    mcp.AddTool(
        "self.wifi.switch",
        "Switch to a previously saved Wi-Fi network. Use when the user says 'switch to Wi-Fi XXX' "
        "or asks to change the current Wi-Fi. Only networks configured before can be used; call "
        "self.wifi.list first if the name is unclear.",
        PropertyList({Property("ssid", kPropertyTypeString)}), WifiSwitchTool);
}

void StartVoiceMemoryAssistant() {
    static bool started = false;
    if (started) {
        return;
    }
    started = true;

    vm::SetRandomSeed(esp_random());

    if (!vm::SystemClock::TimeSynced()) {
        ESP_LOGW(TAG, "系统时间尚未同步，提醒时间可能不准（联网获取服务器时间后恢复）");
    }

    bool sd_ok = MountSdCard();
    if (!sd_ok) {
        Application::GetInstance().Schedule([]() {
            Application::GetInstance().Alert("记忆助手", "SD 卡未挂载，数据无法保存");
        });
    }

    g_service = new vm::Service(g_storage, g_clock, CONFIG_VM_MOUNT_POINT);
    std::string error;
    if (!g_service->Init(error)) {
        ESP_LOGE(TAG, "初始化失败: %s", error.c_str());
    }

    RegisterTools(*g_service);

#if CONFIG_VM_ENABLE_WEB
    xTaskCreate(WebServerTask, "vm_web", 6144, g_service, 3, nullptr);
#endif

#if CONFIG_VM_ENABLE_EPAPER
    xTaskCreate(EpaperTask, "vm_epaper", 8192, g_service, 3, nullptr);
#endif
    xTaskCreate(ReminderTask, "vm_reminder", 8192, g_service, 4, nullptr);

    ESP_LOGI(TAG, "语音记忆助手已启动 (SD=%d)", (int)sd_ok);
}
