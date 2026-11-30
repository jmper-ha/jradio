idf_component_register(SRCS "xmc_0x70.c"
                       REQUIRES bootloader_support esp_rom log)

# The bootloader's own call, from bootloader_esp32s3.c, goes through the wrapper
# below: --wrap takes a reference from another object, which that one is. The
# -u keeps the wrapper in a link that would otherwise drop it as unreferenced.
target_link_libraries(${COMPONENT_LIB} INTERFACE
                      "-Wl,--wrap=bootloader_flash_xmc_startup"
                      "-Wl,-u,__wrap_bootloader_flash_xmc_startup")
