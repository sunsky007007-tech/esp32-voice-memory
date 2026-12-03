#include "vm_mdns.h"

#include <esp_log.h>
#include <mdns.h>

#define TAG "VM_MDNS"

namespace vm {

bool StartMdns(const char* hostname, int http_port) {
    static bool started = false;
    if (started) {
        return true;
    }

    esp_err_t err = mdns_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mdns_init 失败: %s", esp_err_to_name(err));
        return false;
    }

    mdns_hostname_set(hostname);
    mdns_instance_name_set("ESP32 Voice Memory");
    mdns_service_add(nullptr, "_http", "_tcp", (uint16_t)http_port, nullptr, 0);
    started = true;

    ESP_LOGI(TAG, "mDNS 已启动: http://%s.local/", hostname);
    return true;
}

}  // namespace vm
