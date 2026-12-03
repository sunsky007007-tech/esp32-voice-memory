#pragma once

// 在 cmd 的板级构造函数末尾调用一次
void StartVoiceMemoryAssistant();

// 注册已保存 WiFi 的查询与切换工具（self.wifi.list / self.wifi.switch）
void RegisterWifiSwitchTools();
