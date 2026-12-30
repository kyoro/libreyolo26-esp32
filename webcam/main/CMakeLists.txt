set(shared "${CMAKE_CURRENT_LIST_DIR}/../../common")
idf_component_register(SRCS main.cpp camera.cpp detector.cpp network.cpp "${shared}/libreyolo26.cpp"
                       INCLUDE_DIRS . "${shared}"
                       EMBED_TXTFILES index.html)
if(CONFIG_WEBCAM_MODEL_PERSON_BIRD)
    set(model libreyolo26n_person_bird_320x256_s8_p4)
elseif(CONFIG_WEBCAM_MODEL_PERSON_BIRD_FAST)
    set(model libreyolo26n_person_bird_256x192_s8_p4)
else()
    set(model libreyolo26n_320_s8_p4)
endif()
esptool_py_flash_to_partition(flash "model" "${PROJECT_DIR}/../models/${model}.espdl")
