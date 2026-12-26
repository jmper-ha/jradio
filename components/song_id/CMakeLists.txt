# The signature, the request and the reading of the answer come prebuilt
# (lib/esp32s3/libsong_id.a); their sources are kept in a private
# repository. Only the capture of the stream's sound is built here.
idf_component_register(
    SRCS "song_id_capture.c"
    INCLUDE_DIRS "include"
    REQUIRES heap freertos
)
add_prebuilt_library(song_id_prebuilt "${CMAKE_CURRENT_SOURCE_DIR}/lib/esp32s3/libsong_id.a")
target_link_libraries(${COMPONENT_LIB} PUBLIC song_id_prebuilt)
