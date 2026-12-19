cmake_minimum_required(VERSION 3.15)

set(CMAKE_C_COMPILER gcc)
set(CMAKE_CXX_COMPILER g++)


project(canfestival LANGUAGES C CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BUILD_EXAMPLES "Build example executables" ON)

set(PCAN_BASIC_ROOT "$ENV{PCAN_BASIC_ROOT}" CACHE PATH "PCAN-Basic SDK root directory")

# Source files
set(CANFESTIVAL_SRC
    src/dcf.c
    src/emcy.c
    src/lifegrd.c
    src/lss.c
    src/nmtMaster.c
    src/nmtSlave.c
    src/objacces.c
    src/sdo.c
    src/pdo.c
    src/states.c
    src/sync.c
    src/timer.c
)

# Main library
add_library(canfestival STATIC ${CANFESTIVAL_SRC})
target_include_directories(canfestival PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/unix>
)
target_compile_options(canfestival PRIVATE -fPIC -Wall -g -fno-strict-aliasing)
target_compile_definitions(canfestival PUBLIC NOT_USE_DYNAMIC_LOADING CO_ENABLE_LSS CO_ENABLE_LSS_FS DEBUG_ERR_CONSOLE_ON)

install(TARGETS canfestival
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
)
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/include/ DESTINATION include)

# PCAN-Basic driver library
find_path(PCAN_BASIC_INCLUDE_DIR
    NAMES PCANBasic.h
    HINTS
        ${PCAN_BASIC_ROOT}
        ${PCAN_BASIC_ROOT}/Include
        ${PCAN_BASIC_ROOT}/include
        /usr/include
        /usr/local/include
        "C:/Program Files/PEAK-System/PCAN-Basic/Include"
)

find_library(PCAN_BASIC_LIBRARY
    NAMES PCANBasic pcanbasic
    HINTS
        ${PCAN_BASIC_ROOT}
        ${PCAN_BASIC_ROOT}/lib
        ${PCAN_BASIC_ROOT}/lib64
        ${PCAN_BASIC_ROOT}/x86/VC_LIB
        ${PCAN_BASIC_ROOT}/x64/VC_LIB
        ${PCAN_BASIC_ROOT}/Win32/VC_LIB
        /usr/lib
        /usr/local/lib
)

if(NOT PCAN_BASIC_INCLUDE_DIR OR NOT PCAN_BASIC_LIBRARY)
    message(FATAL_ERROR
        "PCAN-Basic SDK not found. Set PCAN_BASIC_ROOT or PCAN_BASIC_INCLUDE_DIR/PCAN_BASIC_LIBRARY. "
        "The legacy PEAK drivers have been removed; this build only supports PCAN-Basic.")
endif()

add_library(canfestival_can_pcan_basic STATIC
    drivers/can_pcan_basic/can_pcan_basic.c
)
target_include_directories(canfestival_can_pcan_basic PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/unix>
    ${PCAN_BASIC_INCLUDE_DIR}
)
target_compile_options(canfestival_can_pcan_basic PRIVATE -fPIC -Wall -g -fno-strict-aliasing)
target_compile_definitions(canfestival_can_pcan_basic PUBLIC NOT_USE_DYNAMIC_LOADING)
target_link_libraries(canfestival_can_pcan_basic PUBLIC ${PCAN_BASIC_LIBRARY})

install(TARGETS canfestival_can_pcan_basic
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
)

# Examples
if(BUILD_EXAMPLES)
    set(SLAVE_APP_C_SRC
        examples/linux/dcf/slave.c
        examples/linux/dcf/od/slavedic.c
    )

    set(MASTER_APP_C_SRC
        examples/linux/dcf/master.c
        examples/linux/dcf/gendcf.c
        examples/linux/dcf/od/masterdic.c
    )

    set(SLAVE_APP_CPP_SRC
        examples/linux/dcf/slave.cpp
        examples/linux/dcf/od/slavedic.c
    )

    set(MASTER_APP_CPP_SRC
        examples/linux/dcf/master.cpp
        examples/linux/dcf/gendcf.c
        examples/linux/dcf/od/masterdic.c
    )

    set(SLAVE_UPDATE_SRC
        examples/linux/dcf/slave_update.cpp
        examples/linux/dcf/od/update_firmware.c
    )

    set(LINK_LIBS canfestival canfestival_can_pcan_basic pthread dl rt)
    set(INCLUDE_DIRS
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/unix>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/timers_unix>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/examples/linux/dcf/od>
    )

    add_executable(slave ${SLAVE_APP_C_SRC})
    target_link_libraries(slave PRIVATE ${LINK_LIBS})
    target_include_directories(slave PRIVATE ${INCLUDE_DIRS})
    install(TARGETS slave RUNTIME DESTINATION bin)

    add_executable(master ${MASTER_APP_C_SRC})
    target_link_libraries(master PRIVATE ${LINK_LIBS})
    target_include_directories(master PRIVATE ${INCLUDE_DIRS})
    install(TARGETS master RUNTIME DESTINATION bin)

    add_executable(slave_cpp ${SLAVE_APP_CPP_SRC})
    target_link_libraries(slave_cpp PRIVATE ${LINK_LIBS})
    target_include_directories(slave_cpp PRIVATE ${INCLUDE_DIRS})
    install(TARGETS slave_cpp RUNTIME DESTINATION bin)

    add_executable(slave_update ${SLAVE_UPDATE_SRC})
    target_link_libraries(slave_update PRIVATE ${LINK_LIBS})
    target_include_directories(slave_update PRIVATE ${INCLUDE_DIRS})
    install(TARGETS slave_update RUNTIME DESTINATION bin)

    add_executable(master_cpp ${MASTER_APP_CPP_SRC})
    target_link_libraries(master_cpp PRIVATE ${LINK_LIBS})
    target_include_directories(master_cpp PRIVATE ${INCLUDE_DIRS})
    install(TARGETS master_cpp RUNTIME DESTINATION bin)

    if(WIN32)
        get_filename_component(PCAN_BASIC_LIB_DIR "${PCAN_BASIC_LIBRARY}" DIRECTORY)
        find_file(PCAN_BASIC_DLL
            NAMES PCANBasic.dll
            HINTS
                "${PCAN_BASIC_LIB_DIR}"
                "${PCAN_BASIC_LIB_DIR}/.."
                "${PCAN_BASIC_LIB_DIR}/../.."
            NO_DEFAULT_PATH
        )
        if(PCAN_BASIC_DLL)
            foreach(target slave master slave_cpp slave_update master_cpp)
                add_custom_command(TARGET ${target} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "${PCAN_BASIC_DLL}" "$<TARGET_FILE_DIR:${target}>"
                )
            endforeach()
        endif()
    endif()
endif()
