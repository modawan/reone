# Builds ControllerImage, which draws the buttons of the controller in use,
# from extern/controllerimage. That holds the library, the tool that makes its
# data file and the licenses of https://github.com/icculus/ControllerImage at
# commit 0460d85, unchanged, and of its standard art the pictures for Xbox 360,
# Xbox One, PlayStation 3 to 5, Switch and Steam Deck controllers. Others get
# those of the Xbox 360's.

set(CONTROLLERIMAGE_DIR ${CMAKE_SOURCE_DIR}/extern/controllerimage)
set(CONTROLLERIMAGE_BIN_DIR ${CMAKE_BINARY_DIR}$<$<CONFIG:Debug>:/debug>/bin)

add_library(controllerimage STATIC ${CONTROLLERIMAGE_DIR}/src/controllerimage.c)
set_target_properties(controllerimage PROPERTIES ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}$<$<CONFIG:Debug>:/debug>/lib)
set_target_properties(controllerimage PROPERTIES DEBUG_POSTFIX "d")
target_include_directories(controllerimage SYSTEM PUBLIC ${CONTROLLERIMAGE_DIR}/src)
if(MSVC)
    target_link_libraries(controllerimage PUBLIC SDL3::SDL3)
else()
    target_include_directories(controllerimage SYSTEM PUBLIC ${SDL3_INCLUDE_DIRS})
    target_link_libraries(controllerimage PUBLIC ${SDL3_LIBRARIES} ${SDL3_LDFLAGS})
endif()

# The tool writes a file for each folder of the art, controllerimage-standard.bin
# for this one, where it is run. The engine reads it from beside itself.
add_executable(make_controllerimage_data ${CONTROLLERIMAGE_DIR}/src/make-controllerimage-data.c)
add_custom_target(create_controllerimage_data ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CONTROLLERIMAGE_BIN_DIR}
    COMMAND ${CMAKE_COMMAND} -E chdir ${CONTROLLERIMAGE_BIN_DIR} $<TARGET_FILE:make_controllerimage_data> ${CONTROLLERIMAGE_DIR}/art
    VERBATIM)
