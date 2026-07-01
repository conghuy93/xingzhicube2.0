# bootloader_components/main overrides the IDF bootloader's own 'main' component.
# MUST re-include bootloader_start.c from IDF, otherwise the bootloader won't boot.
# Our power-latch hook lives in the sibling 'power_latch' component instead.
idf_component_register(
    SRCS "${IDF_PATH}/components/bootloader/subproject/main/bootloader_start.c"
    REQUIRES bootloader bootloader_support
)

idf_build_get_property(scripts BOOTLOADER_LINKER_SCRIPT)
target_linker_script(${COMPONENT_LIB} INTERFACE "${scripts}")
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u bootloader_hooks_include")
