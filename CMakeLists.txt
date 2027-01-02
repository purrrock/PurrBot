cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)


# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME PurrBot)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Core project settings
project(${CMAKE_PROJECT_NAME})
message("Build type: " ${CMAKE_BUILD_TYPE})

# Enable CMake support for ASM and C languages
enable_language(C ASM)

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX generated sources
add_subdirectory(cmake/stm32cubemx)

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

# Add sources to executable
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user sources here
    App/Src/app.c
    App/Src/battery.c
    App/Src/brain.c
    App/Src/buzzer.c
    App/Src/clock_fallback.c
    App/Src/encoders.c
    App/Src/goal.c
    App/Src/imu.c
    App/Src/inputs.c
    App/Src/link.c
    App/Src/log.c
    App/Src/motors.c
    App/Src/mpu6050.c
    App/Src/proto.c
    App/Src/safety.c
    App/Src/speed.c
    App/Src/tof.c
    App/Src/vl53l0x.c
    App/Src/tail.c
)

# Запуск от HSI, если не стартует кварц: см. App/Src/clock_fallback.c
target_link_options(${CMAKE_PROJECT_NAME} PRIVATE -Wl,--wrap=HAL_RCC_OscConfig)

# Add include paths
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined include paths
    App/Inc
)

# Контроль пульса Orange Pi: только для релиза на роботе, см. Docs/Protocol.md
option(PURRBOT_BRAIN_GUARD "Watch Orange Pi heartbeat and control its power" OFF)
if(PURRBOT_BRAIN_GUARD)
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE PURRBOT_BRAIN_GUARD)
endif()

# Add project symbols (macros)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined symbols
)

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Add linked libraries
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx

    # Add user defined libraries
)
