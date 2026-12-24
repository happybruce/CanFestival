cmake_minimum_required(VERSION 3.15)

if(NOT CMAKE_C_COMPILER)
    set(CMAKE_C_COMPILER gcc)
endif()
if(NOT CMAKE_CXX_COMPILER)
    set(CMAKE_CXX_COMPILER g++)
endif()


project(canfestival LANGUAGES C CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BUILD_EXAMPLES "Build example executables" ON)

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

if(WIN32)
    set(CANFESTIVAL_PLATFORM_INCLUDE_DIRS
        ${CMAKE_CURRENT_SOURCE_DIR}/include/win32
        ${CMAKE_CURRENT_SOURCE_DIR}/include/timers_win32
    )
else()
    set(CANFESTIVAL_PLATFORM_INCLUDE_DIRS
        ${CMAKE_CURRENT_SOURCE_DIR}/include/unix
        ${CMAKE_CURRENT_SOURCE_DIR}/include/timers_unix
    )
endif()

# GCC/Clang-only warning and debugging flags; MSVC does not accept these options.
if(MSVC)
    set(CANFESTIVAL_C_FLAGS "")
else()
    set(CANFESTIVAL_C_FLAGS -fPIC -Wall -g -fno-strict-aliasing)
endif()

# Main library
add_library(canfestival STATIC ${CANFESTIVAL_SRC})
target_include_directories(canfestival PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    ${CANFESTIVAL_PLATFORM_INCLUDE_DIRS}
)
target_compile_options(canfestival PRIVATE ${CANFESTIVAL_C_FLAGS})
target_compile_definitions(canfestival PUBLIC NOT_USE_DYNAMIC_LOADING CO_ENABLE_LSS CO_ENABLE_LSS_FS DEBUG_ERR_CONSOLE_ON)

install(TARGETS canfestival
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
)
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/include/ DESTINATION include)

if(WIN32)
    # Windows uses the PEAK-System PCAN-Basic API
    set(PCAN_BASIC_ROOT "$ENV{PCAN_BASIC_ROOT}" CACHE PATH "PCAN-Basic SDK root directory")

    find_path(PCAN_BASIC_INCLUDE_DIR
        NAMES PCANBasic.h
        HINTS
            ${PCAN_BASIC_ROOT}
            ${PCAN_BASIC_ROOT}/Include
            ${PCAN_BASIC_ROOT}/include
            "C:/Program Files/PEAK-System/PCAN-Basic/Include"
            "C:/Program Files (x86)/PEAK-System/PCAN-Basic/Include"
    )

    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(PCAN_BASIC_LIB_ARCH x64)
    else()
        set(PCAN_BASIC_LIB_ARCH x86)
    endif()

    find_library(PCAN_BASIC_LIBRARY
        NAMES PCANBasic
        HINTS
            ${PCAN_BASIC_ROOT}/${PCAN_BASIC_LIB_ARCH}/VC_LIB
            "C:/Program Files/PEAK-System/PCAN-Basic/${PCAN_BASIC_LIB_ARCH}/VC_LIB"
            "C:/Program Files (x86)/PEAK-System/PCAN-Basic/${PCAN_BASIC_LIB_ARCH}/VC_LIB"
            ${PCAN_BASIC_ROOT}
            ${PCAN_BASIC_ROOT}/x86/VC_LIB
            ${PCAN_BASIC_ROOT}/x64/VC_LIB
            ${PCAN_BASIC_ROOT}/Win32/VC_LIB
            "C:/Program Files/PEAK-System/PCAN-Basic/x86/VC_LIB"
            "C:/Program Files/PEAK-System/PCAN-Basic/x64/VC_LIB"
    )

    if(NOT PCAN_BASIC_INCLUDE_DIR OR NOT PCAN_BASIC_LIBRARY)
        message(FATAL_ERROR
            "PCAN-Basic SDK not found. Set PCAN_BASIC_ROOT or PCAN_BASIC_INCLUDE_DIR/PCAN_BASIC_LIBRARY.")
    endif()

    add_library(canfestival_can_pcan_basic STATIC
        drivers/can_pcan_basic/can_pcan_basic.c
        drivers/timers_win32/timers_win32.c
        drivers/win32/win32.c
    )
    target_include_directories(canfestival_can_pcan_basic PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        ${CANFESTIVAL_PLATFORM_INCLUDE_DIRS}
        ${PCAN_BASIC_INCLUDE_DIR}
    )
    target_compile_options(canfestival_can_pcan_basic PRIVATE ${CANFESTIVAL_C_FLAGS})
    target_compile_definitions(canfestival_can_pcan_basic PUBLIC NOT_USE_DYNAMIC_LOADING)
    target_link_libraries(canfestival_can_pcan_basic PUBLIC ${PCAN_BASIC_LIBRARY})

    install(TARGETS canfestival_can_pcan_basic
        ARCHIVE DESTINATION lib
        LIBRARY DESTINATION lib
        RUNTIME DESTINATION bin
    )

    set(CANFESTIVAL_DRIVER_TARGET canfestival_can_pcan_basic)
else()
    # Non-Windows platforms use SocketCAN and do not need PCAN-Basic
    add_library(canfestival_can_socket STATIC
        drivers/can_socket/can_socket.c
        drivers/timers_unix/timers_linux.c
        drivers/unix/unix.c
    )
    target_include_directories(canfestival_can_socket PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        ${CANFESTIVAL_PLATFORM_INCLUDE_DIRS}
    )
    target_compile_options(canfestival_can_socket PRIVATE ${CANFESTIVAL_C_FLAGS})
    target_compile_definitions(canfestival_can_socket PUBLIC NOT_USE_DYNAMIC_LOADING)

    install(TARGETS canfestival_can_socket
        ARCHIVE DESTINATION lib
        LIBRARY DESTINATION lib
        RUNTIME DESTINATION bin
    )

    set(CANFESTIVAL_DRIVER_TARGET canfestival_can_socket)
endif()

# C++ wrapper with a python-canopen-like API
option(BUILD_CPP_WRAPPER "Build the C++ wrapper library" ON)
if(BUILD_CPP_WRAPPER)
    find_package(Threads REQUIRED)
    add_library(canfestival_cpp STATIC cpp/canopen.cpp)
    target_include_directories(canfestival_cpp PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        ${CANFESTIVAL_PLATFORM_INCLUDE_DIRS}
    )
    target_compile_features(canfestival_cpp PUBLIC cxx_std_11)
    target_compile_options(canfestival_cpp PRIVATE ${CANFESTIVAL_C_FLAGS})
    target_link_libraries(canfestival_cpp PUBLIC
        canfestival ${CANFESTIVAL_DRIVER_TARGET} Threads::Threads)

    install(TARGETS canfestival_cpp
        ARCHIVE DESTINATION lib
        LIBRARY DESTINATION lib
        RUNTIME DESTINATION bin
    )
endif()

# Examples
if(BUILD_EXAMPLES)
    if(BUILD_CPP_WRAPPER)
        if(WIN32)
            set(CPP_MASTER_OD_SRC examples/win32test/win32test.c)
            set(CPP_MASTER_OD_INC ${CMAKE_CURRENT_SOURCE_DIR}/examples/win32test)
        else()
            set(CPP_MASTER_OD_SRC examples/linux/dcf/od/masterdic.c)
            set(CPP_MASTER_OD_INC ${CMAKE_CURRENT_SOURCE_DIR}/examples/linux/dcf/od)
        endif()
        add_executable(cpp_master examples/cpp/master.cpp ${CPP_MASTER_OD_SRC})
        target_include_directories(cpp_master PRIVATE ${CPP_MASTER_OD_INC})
        target_link_libraries(cpp_master PRIVATE canfestival_cpp)
        install(TARGETS cpp_master RUNTIME DESTINATION bin)
    endif()

    if(WIN32)
        add_executable(win32test
            examples/win32test/main.c
            examples/win32test/win32test.c
            examples/win32test/win32test.h
        )
        target_include_directories(win32test PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/examples/win32test
        )
        target_link_libraries(win32test PRIVATE canfestival ${CANFESTIVAL_DRIVER_TARGET})
        install(TARGETS win32test RUNTIME DESTINATION bin)
    else()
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

        set(LINK_LIBS canfestival ${CANFESTIVAL_DRIVER_TARGET} pthread dl rt)
        set(INCLUDE_DIRS
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            ${CANFESTIVAL_PLATFORM_INCLUDE_DIRS}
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
    endif()
endif()
