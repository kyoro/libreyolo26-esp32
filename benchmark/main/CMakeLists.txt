set(shared "${CMAKE_CURRENT_LIST_DIR}/../../common")
idf_component_register(SRCS app_main.cpp "${shared}/libreyolo26.cpp" INCLUDE_DIRS "${shared}"
                       REQUIRES esp-dl esp_timer esp_psram
                       EMBED_FILES demo.jpg)
foreach(size 320 416 640)
    esptool_py_flash_to_partition(flash "m${size}" "${PROJECT_DIR}/../models/libreyolo26n_${size}_s8_p4.espdl")
endforeach()
