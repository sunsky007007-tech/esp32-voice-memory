#include "vm_web_server.h"

#include <esp_http_server.h>
#include <esp_log.h>
#include <sys/types.h>

#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <vector>

#include "vm_idea.h"
#include "vm_json.h"
#include "vm_knowledge.h"
#include "vm_todo.h"

#define TAG "VM_WEB"

extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[] asm("_binary_index_html_end");

namespace vm {
namespace {

Service* g_service = nullptr;
httpd_handle_t g_server = nullptr;

std::string UrlDecode(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            auto hex = [](char c) -> int {
                if (c >= '0' && c <= '9') {
                    return c - '0';
                }
                if (c >= 'a' && c <= 'f') {
                    return c - 'a' + 10;
                }
                if (c >= 'A' && c <= 'F') {
                    return c - 'A' + 10;
                }
                return -1;
            };
            int hi = hex(text[i + 1]);
            int lo = hex(text[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back((char)((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        if (text[i] == '+') {
            out.push_back(' ');
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::string QueryParam(httpd_req_t* req, const char* key, const std::string& fallback = "") {
    char query[512];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) {
        return fallback;
    }
    char value[512];
    if (httpd_query_key_value(query, key, value, sizeof(value)) != ESP_OK) {
        return fallback;
    }
    return UrlDecode(value);
}

std::string ReadBody(httpd_req_t* req) {
    if (req->content_len <= 0 || req->content_len > 64 * 1024) {
        return "";
    }
    std::string body;
    body.reserve((size_t)req->content_len);
    char buffer[512];
    int remaining = req->content_len;
    while (remaining > 0) {
        int want = remaining > (int)sizeof(buffer) ? (int)sizeof(buffer) : remaining;
        int n = httpd_req_recv(req, buffer, want);
        if (n <= 0) {
            if (n == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            return "";
        }
        body.append(buffer, (size_t)n);
        remaining -= n;
    }
    return body;
}

std::string ErrorJson(const std::string& message) {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", false);
    cJSON_AddStringToObject(root, "error", message.c_str());
    std::string out = PrintJson(root);
    cJSON_Delete(root);
    return out;
}

esp_err_t SendJson(httpd_req_t* req, const std::string& body, const char* status = "200 OK") {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, body.data(), (ssize_t)body.size());
}

esp_err_t SendOk(httpd_req_t* req, const std::string& data, const char* status = "200 OK") {
    std::string body = "{\"ok\":true,\"data\":" + (data.empty() ? "null" : data) + "}";
    return SendJson(req, body, status);
}

esp_err_t SendError(httpd_req_t* req, const std::string& message, const char* status = "400 Bad Request") {
    return SendJson(req, ErrorJson(message), status);
}

std::string PathId(httpd_req_t* req, const std::string& prefix) {
    std::string path = req->uri;
    size_t query = path.find('?');
    if (query != std::string::npos) {
        path.resize(query);
    }
    if (path.compare(0, prefix.size(), prefix) != 0) {
        return "";
    }
    std::string rest = path.substr(prefix.size());
    if (rest.empty() || rest.find('/') != std::string::npos) {
        return "";
    }
    return UrlDecode(rest);
}

TodoDraft DraftFromJson(const cJSON* root) {
    TodoDraft draft;
    draft.title = JsonString(root, "title");
    draft.description = JsonString(root, "description");
    draft.due_date = JsonString(root, "due_date");
    draft.due_time = JsonString(root, "due_time");
    draft.rrule = JsonString(root, "rrule");
    draft.priority = JsonString(root, "priority");
    draft.tags = JsonString(root, "tags");
    draft.source = JsonString(root, "source", "web");
    return draft;
}

#if CONFIG_HTTPD_WS_SUPPORT
class WsHub {
  public:
    void Attach(httpd_handle_t server) { server_ = server; }

    void Add(int fd) {
        std::lock_guard<std::mutex> lock(mutex_);
        fds_.insert(fd);
    }

    void Remove(int fd) {
        std::lock_guard<std::mutex> lock(mutex_);
        fds_.erase(fd);
    }

    void Broadcast(const std::string& text) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (server_ == nullptr || fds_.empty()) {
            return;
        }
        httpd_ws_frame_t frame = {};
        frame.type = HTTPD_WS_TYPE_TEXT;
        frame.payload = (uint8_t*)text.data();
        frame.len = text.size();
        std::vector<int> dead;
        for (int fd : fds_) {
            if (httpd_ws_send_frame_async(server_, fd, &frame) != ESP_OK) {
                dead.push_back(fd);
            }
        }
        for (int fd : dead) {
            fds_.erase(fd);
        }
    }

  private:
    httpd_handle_t server_ = nullptr;
    std::mutex mutex_;
    std::set<int> fds_;
};

WsHub g_hub;

esp_err_t HandleWs(httpd_req_t* req) {
    int fd = httpd_req_to_sockfd(req);
    if (req->method == HTTP_GET) {
        g_hub.Add(fd);
        ESP_LOGI(TAG, "WebSocket connected, fd=%d", fd);
        return ESP_OK;
    }

    httpd_ws_frame_t frame = {};
    frame.type = HTTPD_WS_TYPE_TEXT;
    esp_err_t ret = httpd_ws_recv_frame(req, &frame, 0);
    if (ret != ESP_OK) {
        g_hub.Remove(fd);
        return ret;
    }
    if (frame.type == HTTPD_WS_TYPE_CLOSE) {
        g_hub.Remove(fd);
        return ESP_OK;
    }
    if (frame.len > 0) {
        std::vector<uint8_t> payload(frame.len + 1, 0);
        frame.payload = payload.data();
        ret = httpd_ws_recv_frame(req, &frame, frame.len);
        if (ret != ESP_OK) {
            return ret;
        }
    }
    const char* pong = "{\"type\":\"pong\"}";
    httpd_ws_frame_t reply = {};
    reply.type = HTTPD_WS_TYPE_TEXT;
    reply.payload = (uint8_t*)pong;
    reply.len = std::strlen(pong);
    return httpd_ws_send_frame(req, &reply);
}
#endif  // CONFIG_HTTPD_WS_SUPPORT

esp_err_t HandleIndex(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, (const char*)index_html_start,
                           (ssize_t)(index_html_end - index_html_start));
}

esp_err_t HandleFavicon(httpd_req_t* req) {
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, nullptr, 0);
}

esp_err_t HandleStatus(httpd_req_t* req) {
    std::string error;
    std::string summary = g_service->SummaryJson("", error);
    if (!error.empty()) {
        return SendError(req, error, "500 Internal Server Error");
    }
    return SendOk(req, summary);
}

esp_err_t HandleSummary(httpd_req_t* req) {
    std::string error;
    std::string summary = g_service->SummaryJson(QueryParam(req, "date"), error);
    if (!error.empty()) {
        return SendError(req, error);
    }
    return SendOk(req, summary);
}

esp_err_t HandleTodoList(httpd_req_t* req) {
    TodoQuery query;
    query.date = QueryParam(req, "date");
    query.range = QueryParam(req, "range");
    query.status = QueryParam(req, "status", "all");
    query.tag = QueryParam(req, "tag");
    query.limit = std::atoi(QueryParam(req, "limit", "200").c_str());
    std::vector<Todo> items;
    std::string error;
    if (!g_service->todos().List(query, items, error)) {
        return SendError(req, error);
    }
    return SendOk(req, TodoListToJson(items));
}

esp_err_t HandleTodoCreate(httpd_req_t* req) {
    std::string body = ReadBody(req);
    JsonPtr root = ParseJson(body);
    if (!root) {
        return SendError(req, "请求体不是合法 JSON");
    }
    TodoDraft draft = DraftFromJson(root.get());
    draft.source = "web";
    Todo todo;
    std::string error;
    if (!g_service->todos().Create(draft, todo, error)) {
        return SendError(req, error);
    }
    NotifyWebDataChanged("todo");
    return SendOk(req, TodoToJson(todo), "201 Created");
}

esp_err_t HandleTodoItem(httpd_req_t* req) {
    std::string id = PathId(req, "/api/todos/");
    if (id.empty()) {
        return SendError(req, "缺少待办 ID");
    }
    std::string error;

    if (req->method == HTTP_GET) {
        Todo todo;
        if (!g_service->todos().Get(id, todo, error)) {
            return SendError(req, error, "404 Not Found");
        }
        return SendOk(req, TodoToJson(todo));
    }

    if (req->method == HTTP_PUT) {
        std::string body = ReadBody(req);
        JsonPtr root = ParseJson(body);
        if (!root) {
            return SendError(req, "请求体不是合法 JSON");
        }
        const cJSON* completed = cJSON_GetObjectItemCaseSensitive(root.get(), "completed");
        Todo todo;
        if (cJSON_IsBool(completed)) {
            if (!g_service->todos().SetCompleted(id, cJSON_IsTrue(completed) != 0, todo, error)) {
                return SendError(req, error);
            }
        } else {
            TodoDraft patch = DraftFromJson(root.get());
            if (!g_service->todos().Update(id, patch, todo, error)) {
                return SendError(req, error);
            }
        }
        NotifyWebDataChanged("todo");
        return SendOk(req, TodoToJson(todo));
    }

    if (req->method == HTTP_DELETE) {
        if (!g_service->todos().Delete(id, error)) {
            return SendError(req, error);
        }
        NotifyWebDataChanged("todo");
        return SendOk(req, "null");
    }
    return SendError(req, "不支持的方法", "405 Method Not Allowed");
}

esp_err_t HandleCalendar(httpd_req_t* req) {
    std::string month = QueryParam(req, "month");
    if (month.empty()) {
        DateTime now = g_service->clock().Now();
        month = FormatMonth(now);
    }
    std::string json;
    std::string error;
    if (!g_service->todos().Calendar(month, json, error)) {
        return SendError(req, error);
    }
    return SendOk(req, json);
}

esp_err_t HandleIdeaList(httpd_req_t* req) {
    std::vector<Idea> items;
    std::string error;
    int limit = std::atoi(QueryParam(req, "limit", "100").c_str());
    if (!g_service->ideas().List(QueryParam(req, "category"), QueryParam(req, "status"), limit,
                                 items, error)) {
        return SendError(req, error);
    }
    return SendOk(req, IdeaListToJson(items));
}

esp_err_t HandleIdeaCreate(httpd_req_t* req) {
    std::string body = ReadBody(req);
    JsonPtr root = ParseJson(body);
    if (!root) {
        return SendError(req, "请求体不是合法 JSON");
    }
    Idea idea;
    std::string error;
    if (!g_service->ideas().Create(JsonString(root.get(), "content"),
                                   JsonString(root.get(), "category"),
                                   JsonString(root.get(), "tags"), idea, error)) {
        return SendError(req, error);
    }
    NotifyWebDataChanged("idea");
    return SendOk(req, PrintJson(IdeaToJsonObject(idea)), "201 Created");
}

esp_err_t HandleIdeaDelete(httpd_req_t* req) {
    std::string id = PathId(req, "/api/ideas/");
    if (id.empty()) {
        return SendError(req, "缺少想法 ID");
    }
    std::string error;
    if (!g_service->ideas().Delete(id, error)) {
        return SendError(req, error, "404 Not Found");
    }
    NotifyWebDataChanged("idea");
    return SendOk(req, "null");
}

esp_err_t HandleIdeaConvert(httpd_req_t* req) {
    std::string body = ReadBody(req);
    JsonPtr root = ParseJson(body);
    if (!root) {
        return SendError(req, "请求体不是合法 JSON");
    }
    std::string id = JsonString(root.get(), "id");
    TodoDraft schedule;
    schedule.due_date = JsonString(root.get(), "due_date");
    schedule.due_time = JsonString(root.get(), "due_time");
    schedule.rrule = JsonString(root.get(), "rrule");
    schedule.priority = JsonString(root.get(), "priority");
    Todo todo;
    std::string error;
    if (!g_service->ideas().Convert(id, schedule, g_service->todos(), todo, error)) {
        return SendError(req, error);
    }
    NotifyWebDataChanged("idea");
    NotifyWebDataChanged("todo");
    return SendOk(req, TodoToJson(todo), "201 Created");
}

esp_err_t HandleKnowledgeList(httpd_req_t* req) {
    std::vector<Knowledge> items;
    std::string error;
    int limit = std::atoi(QueryParam(req, "limit", "30").c_str());
    if (!g_service->knowledge().Search(QueryParam(req, "q"), QueryParam(req, "category"), limit,
                                       items, error)) {
        return SendError(req, error);
    }
    return SendOk(req, KnowledgeListToJson(items));
}

esp_err_t HandleKnowledgeCreate(httpd_req_t* req) {
    std::string body = ReadBody(req);
    JsonPtr root = ParseJson(body);
    if (!root) {
        return SendError(req, "请求体不是合法 JSON");
    }
    KnowledgeDraft draft;
    draft.title = JsonString(root.get(), "title");
    draft.content = JsonString(root.get(), "content");
    draft.category = JsonString(root.get(), "category");
    draft.sub_category = JsonString(root.get(), "sub_category");
    draft.keywords = JsonString(root.get(), "keywords");
    draft.tags = JsonString(root.get(), "tags");
    draft.importance = JsonInt(root.get(), "importance", 3);
    Knowledge item;
    std::string error;
    if (!g_service->knowledge().Create(draft, item, error)) {
        return SendError(req, error);
    }
    NotifyWebDataChanged("knowledge");
    return SendOk(req, PrintJson(KnowledgeToJsonObject(item)), "201 Created");
}

esp_err_t HandleKnowledgeItem(httpd_req_t* req) {
    std::string id = PathId(req, "/api/knowledge/");
    if (id.empty()) {
        return SendError(req, "缺少知识 ID");
    }
    std::string error;
    if (req->method == HTTP_GET) {
        Knowledge item;
        if (!g_service->knowledge().Get(id, item, error)) {
            return SendError(req, error, "404 Not Found");
        }
        return SendOk(req, PrintJson(KnowledgeToJsonObject(item)));
    }
    if (req->method == HTTP_PUT) {
        std::string body = ReadBody(req);
        JsonPtr root = ParseJson(body);
        if (!root) {
            return SendError(req, "请求体不是合法 JSON");
        }
        KnowledgeDraft patch;
        patch.title = JsonString(root.get(), "title");
        patch.content = JsonString(root.get(), "content");
        patch.category = JsonString(root.get(), "category");
        patch.sub_category = JsonString(root.get(), "sub_category");
        patch.keywords = JsonString(root.get(), "keywords");
        patch.tags = JsonString(root.get(), "tags");
        patch.importance = JsonInt(root.get(), "importance", 0);
        Knowledge item;
        if (!g_service->knowledge().Update(id, patch, item, error)) {
            return SendError(req, error);
        }
        NotifyWebDataChanged("knowledge");
        return SendOk(req, PrintJson(KnowledgeToJsonObject(item)));
    }
    if (req->method == HTTP_DELETE) {
        if (!g_service->knowledge().Delete(id, error)) {
            return SendError(req, error, "404 Not Found");
        }
        NotifyWebDataChanged("knowledge");
        return SendOk(req, "null");
    }
    return SendError(req, "不支持的方法", "405 Method Not Allowed");
}

esp_err_t HandleBackup(httpd_req_t* req) {
    std::string error;
    if (!g_service->Backup(error)) {
        return SendError(req, error, "500 Internal Server Error");
    }
    return SendOk(req, "{\"message\":\"备份完成\"}");
}

esp_err_t HandleExport(httpd_req_t* req) {
    std::string body = g_service->ExportJson();
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=voice_memory.json");
    return httpd_resp_send(req, body.data(), (ssize_t)body.size());
}

void Register(httpd_handle_t server, const char* uri, httpd_method_t method,
              esp_err_t (*handler)(httpd_req_t*)) {
    httpd_uri_t entry = {};
    entry.uri = uri;
    entry.method = method;
    entry.handler = handler;
    entry.user_ctx = nullptr;
    esp_err_t err = httpd_register_uri_handler(server, &entry);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "register %s failed: %s", uri, esp_err_to_name(err));
    }
}

}  // namespace

bool StartWebServer(Service& service, int port) {
    if (g_server != nullptr) {
        return true;
    }
    g_service = &service;

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = port;
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.max_uri_handlers = 32;
    config.max_open_sockets = 5;
    config.stack_size = 16384;
    config.lru_purge_enable = true;

    esp_err_t err = httpd_start(&g_server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed: %s", esp_err_to_name(err));
        g_server = nullptr;
        return false;
    }

    Register(g_server, "/", HTTP_GET, HandleIndex);
    Register(g_server, "/index.html", HTTP_GET, HandleIndex);
    Register(g_server, "/favicon.ico", HTTP_GET, HandleFavicon);
    Register(g_server, "/api/status", HTTP_GET, HandleStatus);
    Register(g_server, "/api/summary", HTTP_GET, HandleSummary);
    Register(g_server, "/api/todos", HTTP_GET, HandleTodoList);
    Register(g_server, "/api/todos", HTTP_POST, HandleTodoCreate);
    Register(g_server, "/api/todos/*", HTTP_GET, HandleTodoItem);
    Register(g_server, "/api/todos/*", HTTP_PUT, HandleTodoItem);
    Register(g_server, "/api/todos/*", HTTP_DELETE, HandleTodoItem);
    Register(g_server, "/api/calendar", HTTP_GET, HandleCalendar);
    Register(g_server, "/api/ideas", HTTP_GET, HandleIdeaList);
    Register(g_server, "/api/ideas", HTTP_POST, HandleIdeaCreate);
    Register(g_server, "/api/ideas/*", HTTP_DELETE, HandleIdeaDelete);
    Register(g_server, "/api/convert", HTTP_POST, HandleIdeaConvert);
    Register(g_server, "/api/knowledge", HTTP_GET, HandleKnowledgeList);
    Register(g_server, "/api/knowledge", HTTP_POST, HandleKnowledgeCreate);
    Register(g_server, "/api/knowledge/*", HTTP_GET, HandleKnowledgeItem);
    Register(g_server, "/api/knowledge/*", HTTP_PUT, HandleKnowledgeItem);
    Register(g_server, "/api/knowledge/*", HTTP_DELETE, HandleKnowledgeItem);
    Register(g_server, "/api/backup", HTTP_POST, HandleBackup);
    Register(g_server, "/api/export", HTTP_GET, HandleExport);

#if CONFIG_HTTPD_WS_SUPPORT
    g_hub.Attach(g_server);
    httpd_uri_t ws = {};
    ws.uri = "/ws";
    ws.method = HTTP_GET;
    ws.handler = HandleWs;
    ws.is_websocket = true;
    if (httpd_register_uri_handler(g_server, &ws) != ESP_OK) {
        ESP_LOGE(TAG, "register /ws failed");
    }
#endif

    ESP_LOGI(TAG, "web server started on port %d", port);
    return true;
}

void StopWebServer() {
    if (g_server != nullptr) {
        httpd_stop(g_server);
        g_server = nullptr;
        g_service = nullptr;
    }
}

bool WebServerRunning() {
    return g_server != nullptr;
}

void NotifyWebDataChanged(const std::string& entity) {
#if CONFIG_HTTPD_WS_SUPPORT
    g_hub.Broadcast("{\"type\":\"data_changed\",\"data\":{\"entity\":\"" + entity + "\"}}");
#else
    (void)entity;
#endif
}

void NotifyWebReminder(const Todo& todo) {
#if CONFIG_HTTPD_WS_SUPPORT
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "type", "todo_reminder");
    cJSON* data = cJSON_AddObjectToObject(root, "data");
    cJSON_AddStringToObject(data, "id", todo.id.c_str());
    cJSON_AddStringToObject(data, "title", todo.title.c_str());
    cJSON_AddStringToObject(data, "dtstart", todo.dtstart.c_str());
    std::string text = PrintJson(root);
    cJSON_Delete(root);
    g_hub.Broadcast(text);
#else
    (void)todo;
#endif
}

}  // namespace vm
