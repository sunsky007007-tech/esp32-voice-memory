#pragma once

#include <string>

#include "vm_service.h"

namespace vm {

bool StartWebServer(Service& service, int port);
void StopWebServer();
bool WebServerRunning();

// 数据变更 / 到期提醒推送（WebSocket，未启用时为空操作）
void NotifyWebDataChanged(const std::string& entity);
void NotifyWebReminder(const Todo& todo);

}  // namespace vm
