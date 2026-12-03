idf_component_register(
    SRCS
        "src/vm_json.cpp"
        "src/vm_time.cpp"
        "src/vm_util.cpp"
        "src/vm_storage.cpp"
        "src/vm_rrule.cpp"
        "src/vm_todo.cpp"
        "src/vm_idea.cpp"
        "src/vm_knowledge.cpp"
        "src/vm_service.cpp"
        "idf/vm_clock.cpp"
        "idf/vm_web_server.cpp"
        "idf/vm_mdns.cpp"
    INCLUDE_DIRS "include"
    EMBED_FILES "web/index.html"
    REQUIRES
        espressif__cjson
        espressif__mdns
        esp_http_server
        fatfs
        esp_driver_sdmmc
)

# 核心层保持 C++17，便于主机侧仿真复用
target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17>)
