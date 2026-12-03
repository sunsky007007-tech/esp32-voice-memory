#pragma once

namespace vm {

// 启动 mDNS，使设备可通过固定域名访问（如 http://xiaozhi.local/），
// 与所在网络分配的 IP 无关。需在联网拿到 IP 后调用。
bool StartMdns(const char* hostname, int http_port = 80);

}  // namespace vm
