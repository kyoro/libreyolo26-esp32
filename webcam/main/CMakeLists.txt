set(shared "${CMAKE_CURRENT_LIST_DIR}/../../common")
idf_component_register(SRCS main.cpp camera.cpp detector.cpp network.cpp "${shared}/libreyolo26.cpp"
                       INCLUDE_DIRS . "${shared}"
                       EMBED_TXTFILES index.html)
esptool_py_flash_to_partition(flash "m320" "${PROJECT_DIR}/../models/libreyolo26n_320_s8_p4.espdl")
