cmake_minimum_required(VERSION 3.15)
project(lab-1 C)

set(CMAKE_C_STANDARD 11)

add_executable(lab-1-switch-algo
        main.c
        logger.c
        ipc.c
        pa2345.c
        lib.c
        ipc.h
        lib.h
        common.h
        banking.h
        pa2345.h)

target_link_libraries(lab-1-switch-algo PRIVATE ${CMAKE_SOURCE_DIR}/libruntime.so)