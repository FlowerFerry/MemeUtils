cmake_minimum_required(VERSION 3.20)

project(unit_tests)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(GIT_HOST "github.com" CACHE STRING "Git host")

message(STATUS "PROJECT_NAME: ${PROJECT_NAME}")

include(FetchContent)

# ── Catch2 ────────────────────────────────────────────────────────────────────
FetchContent_Declare(
  Catch2
  GIT_REPOSITORY https://${GIT_HOST}/catchorg/Catch2.git
  GIT_TAG v3.7.1
)
FetchContent_MakeAvailable(Catch2)

# ── MemeString ────────────────────────────────────────────────────────────────
FetchContent_Declare(
  MemeString
  GIT_REPOSITORY https://${GIT_HOST}/FlowerFerry/MemeString.git
  GIT_TAG develop
  SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/deps/MemeString
)
FetchContent_Populate(MemeString)
add_subdirectory(deps/MemeString)

# ── concurrentqueue ───────────────────────────────────────────────────────────
FetchContent_Declare(
  concurrentqueue
  GIT_REPOSITORY https://${GIT_HOST}/cameron314/concurrentqueue.git
  # Source: https://github.com/cameron314/concurrentqueue
  # Upgrade: bump the tag, then rebuild and run the whole suite before committing.
  GIT_TAG v1.0.5
  SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/deps/concurrentqueue
)
FetchContent_Populate(concurrentqueue)
add_subdirectory(deps/concurrentqueue)

# ── span-lite ─────────────────────────────────────────────────────────────────
FetchContent_Declare(
  span-lite
  GIT_REPOSITORY https://${GIT_HOST}/martinmoene/span-lite.git
  # Source: https://github.com/martinmoene/span-lite
  # Upgrade: bump the tag, then rebuild and run the whole suite before committing.
  GIT_TAG v0.11.0
  GIT_SUBMODULES ""
  SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/deps/span-lite
)
FetchContent_Populate(span-lite)

# ── yyjson ────────────────────────────────────────────────────────────────────
FetchContent_Declare(
  yyjson
  GIT_REPOSITORY https://${GIT_HOST}/ibireme/yyjson.git
  GIT_TAG 0.10.0
  SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/deps/yyjson
)
set(YYJSON_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YYJSON_BUILD_FUZZER OFF CACHE BOOL "" FORCE)
set(YYJSON_BUILD_DOC OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(yyjson)

# ── rapidjson (header-only, populate only) ───────────────────────────────────
FetchContent_Declare(
  rapidjson
  GIT_REPOSITORY https://${GIT_HOST}/Tencent/rapidjson.git
  # Source: https://github.com/Tencent/rapidjson
  # Not v1.1.0: its GenericStringRef assigns to a const member, which GCC 15
  # rejects outright under -Wtemplate-body. 862c39be ("Explicitly disable copy
  # assignment operator") fixes it; this commit is the current master head.
  # Upgrade: bump the hash, then rebuild and run the whole suite before committing.
  GIT_TAG 297637bc0a0f00dc504dbc1a47ebdaa577f8ae19
  GIT_SUBMODULES ""
  SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/deps/rapidjson
)
FetchContent_Populate(rapidjson)

# ── Test executable ───────────────────────────────────────────────────────────
enable_testing()

# MemeString is pulled in as a subproject and calls enable_testing() itself.
# Now that CTest is enabled at this level, its tests_not_configured
# placeholder (a deliberately failing test registered when MemeString's own
# tests are off) would be picked up by our ctest run.  Ignore it so only this
# project's tests are executed.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/CTestCustom.cmake"
"set(CTEST_CUSTOM_TESTS_IGNORE \"tests_not_configured\")\n")

set(SOURCES
    test_value_range.cpp
    test_value_range_macro.cpp
    test_emmc.cpp
    test_emmc_sysfs.cpp
    test_serial_number.cpp
    test_file_compare.cpp
    test_net_address.cpp
    test_net_cmsghdr.cpp
    test_log_level.cpp
    test_future_watcher.cpp
    test_dispatcher.cpp
    test_dispatcher_enqueue_failure.cpp
    test_crc16.cpp
    test_locale_tag.cpp
    test_exprtk_extract.cpp
    test_exprtk_loop_guard.cpp
    test_exprtk_noncoded.cpp
    test_program_path.cpp
    test_span2d.cpp
    test_yyjson_number.cpp
    test_rapidjson_to_yyjson.cpp
    test_rec_dir_path.cpp
    test_include_mmutils.c
    test_include_span2d.cpp
    test_include_dispatcher.cpp
    test_include_yyjson_number.cpp
    test_service.cpp
)

if(WIN32)
    list(APPEND SOURCES test_rec_dir_path_win.cpp test_firewall.cpp)
#    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../include/mmutils/sync/os/windows/process_mutex.h")
#        list(APPEND SOURCES test_process_mutex.cpp)
#    endif()
endif()

# Some checkouts include the in-progress translation API. Its file loaders
# are still declarations, but the string and fallback logic can run now.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../include/mmutilspp/locale/translation.h")
    # Some versions of MemeString's synchronized.h do not compile with Clang.
    include(CheckIncludeFileCXX)
    include(CMakePushCheckState)
    cmake_push_check_state(RESET)
    set(CMAKE_REQUIRED_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/deps/MemeString/include")
    check_include_file_cxx("megopp/thrd/synchronized.h" MEMEUTILS_HAVE_SYNCHRONIZED)
    cmake_pop_check_state()
    if(MEMEUTILS_HAVE_SYNCHRONIZED)
        list(APPEND SOURCES test_translation.cpp)
        option(MEMEUTILS_TEST_MO_LOADER "Build cases requiring load_from_mo_file definitions" OFF)
        if(MEMEUTILS_TEST_MO_LOADER)
            set_source_files_properties(test_translation.cpp PROPERTIES COMPILE_DEFINITIONS MEMEUTILS_TEST_MO_LOADER)
        endif()
    else()
        message(WARNING "Skipping translation tests because megopp/thrd/synchronized.h did not compile")
    endif()
endif()

add_executable(${PROJECT_NAME} ${SOURCES})

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_17)

set(PARENT_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../include")
cmake_path(NORMAL_PATH PARENT_INCLUDE_DIR)
message(STATUS "PARENT_INCLUDE_DIR: ${PARENT_INCLUDE_DIR}")

target_include_directories(${PROJECT_NAME} PRIVATE
    ${PARENT_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/MemeString/include
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/span-lite/include
    ${rapidjson_SOURCE_DIR}/include
)

if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE ws2_32)
    # <dirent.h> shim for test_emmc_sysfs.cpp, which compiles the Linux-only
    # emmc.h sysfs branch on Windows against a fake sysfs provider.
    target_include_directories(${PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/test_support/win_dirent)
endif()

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /utf-8)
endif()

target_link_libraries(${PROJECT_NAME} PRIVATE
    Catch2::Catch2WithMain
    ${MEMESTRING_PROJECT_NAME}
    concurrentqueue
    yyjson
)

add_test(NAME MemeUtils.UnitTests COMMAND ${PROJECT_NAME})

add_custom_command(
  TARGET ${PROJECT_NAME} POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
  $<TARGET_FILE:${MEMESTRING_PROJECT_NAME}>
  $<TARGET_FILE_DIR:${PROJECT_NAME}>
)
