# Builds the Tracy profiler's client from the subtree in extern/tracy, which
# holds only public/ and LICENSE of https://github.com/wolfpld/tracy.
# doc/profiling.md has the steps for an update.

find_package(Threads REQUIRED)

set(TRACY_DIR ${CMAKE_SOURCE_DIR}/extern/tracy)

add_library(tracy STATIC ${TRACY_DIR}/TracyClient.cpp)
set_target_properties(tracy PROPERTIES ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}$<$<CONFIG:Debug>:/debug>/lib)
set_target_properties(tracy PROPERTIES DEBUG_POSTFIX "d")
target_include_directories(tracy SYSTEM PUBLIC ${TRACY_DIR})

# Tracy's headers read these as well, so every file that includes them sees
# the same set. The client records nothing until a profiler connects, and it
# accepts connections from this machine only. Its crash handler stays out, so
# reone's crash report keeps the signals and exceptions it handles.
target_compile_definitions(tracy PUBLIC
    TRACY_ENABLE
    TRACY_ON_DEMAND
    TRACY_ONLY_LOCALHOST
    TRACY_NO_BROADCAST
    TRACY_NO_CRASH_HANDLER)

target_link_libraries(tracy PUBLIC Threads::Threads ${CMAKE_DL_LIBS})

# MSVC builds read backtraces through dbghelp, which is single-threaded and
# which Tracy uses too. Both take the lock in crashreport/windows.cpp, whose
# functions start with this prefix.
if(MSVC)
    target_compile_definitions(tracy PRIVATE TRACY_DBGHELP_LOCK=ReoneDbgHelp)
endif()

# MSVC builds pick these libraries up from pragmas in the client's source, and
# MinGW needs them named. Below Windows 8.1 the client leaves its system
# tracing out, so its sources are built for Windows 10, as Tracy's own build
# does for MinGW. No Tracy header reads the version.
if(WIN32 AND NOT MSVC)
    target_link_libraries(tracy PUBLIC ws2_32 dbghelp secur32)
    target_compile_definitions(tracy PRIVATE WINVER=0x0A00 _WIN32_WINNT=0x0A00)
endif()
