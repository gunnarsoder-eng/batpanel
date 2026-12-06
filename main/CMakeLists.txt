# Egna typsnitt med å/ä/ö läggs i main/fonts/ (se README) och tas med automatiskt
file(GLOB FONT_SRCS "${CMAKE_CURRENT_LIST_DIR}/fonts/*.c")

idf_component_register(
    SRCS "main.c" "ui.c" "signalk.c" "boat_data.c" "settings.c" ${FONT_SRCS}
    INCLUDE_DIRS "."
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE LV_LVGL_H_INCLUDE_SIMPLE=1)
if(FONT_SRCS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BOAT_CUSTOM_FONTS=1)
endif()
