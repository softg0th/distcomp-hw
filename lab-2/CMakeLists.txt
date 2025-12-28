cmake_minimum_required(VERSION 3.15)
project(lab-1 C)

set(CMAKE_C_STANDARD 11)

add_executable(lab-2
        main.c
        ipc.c
        lib.c
        logger.c
        banking.c
        lib.h
        ipc.h
        logger.h
        banking.h
        pa2345.h)
