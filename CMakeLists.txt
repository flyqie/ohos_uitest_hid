cmake_minimum_required(VERSION 3.28)
project(uitest_agent_hid C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_SKIP_RPATH TRUE)

add_library(agent SHARED
        agent.c
        uitest.c
        queue.c
)

set(LWS_WITH_SSL OFF CACHE BOOL "" FORCE)
set(LWS_WITH_SHARED OFF CACHE BOOL "" FORCE)
set(LWS_WITHOUT_TESTAPPS ON CACHE BOOL "" FORCE)
set(LWS_WITHOUT_TEST_SERVER ON CACHE BOOL "" FORCE)
set(LWS_WITHOUT_TEST_CLIENT ON CACHE BOOL "" FORCE)
set(LWS_WITHOUT_TEST_PING ON CACHE BOOL "" FORCE)
set(LWS_WITH_BUNDLED_ZLIB_DEFAULT OFF CACHE BOOL "" FORCE)
add_subdirectory(vendor/libwebsockets third_libwebsockets)
target_include_directories(agent PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/vendor/libwebsockets/include)

set(BUILD_SHARED_LIBS_OLD ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
add_subdirectory(vendor/yyjson)
target_include_directories(agent PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/vendor/yyjson/src)
set(BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS_OLD} CACHE BOOL "" FORCE)

target_link_libraries(agent PRIVATE
        hilog_ndk.z
        deviceinfo_ndk.z
        z
        native_display_manager
        websockets
        yyjson
)
target_compile_options(agent PRIVATE -ffunction-sections -fdata-sections)
set_target_properties(agent PROPERTIES LINK_FLAGS "-Wl,--gc-sections")
