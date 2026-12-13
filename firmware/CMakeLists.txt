# Set the minimum version of CMake that can be used
cmake_minimum_required(VERSION 3.20)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)
set(CMAKE_C_COMPILER_FORCED TRUE)
set(CMAKE_CXX_COMPILER_FORCED TRUE)

# Set target definition variables required by the toolchain file
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/target.cmake)

# Set the toolchain file for cross-compilation
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/gcc-arm-none-eabi.cmake)

# Project definition
project(I2S-ADC)

# Enable CMake support for ASM and C/CPP languages
enable_language(C ASM)

set(PROJECT_NAME I2S-ADC)

# Keep the MCU-specific linker script available in the build directory.
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/STM32F446VCTX_FLASH.ld"
  "${CMAKE_CURRENT_BINARY_DIR}/STM32F446VCTX_FLASH.ld"
  COPYONLY
)

# Create an executable object type
add_executable(${PROJECT_NAME})

set_target_properties(${PROJECT_NAME} PROPERTIES
  LINK_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/STM32F446VCTX_FLASH.ld"
)

# Include additional CMake files for flags, components, and files
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/flags.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/components.cmake)

# Compile only the application, the TinyUSB device/audio stack, its STM32 DWC2
# device-controller port, and the HAL modules used by the CubeMX peripherals.
# The generated files.cmake also lists compiler-identification programs and
# every TinyUSB host/platform port, neither of which belongs in this firmware.
target_sources(${PROJECT_NAME} PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/main.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/audio_stream.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/usb_descriptors.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/stm32f4xx_hal_msp.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/stm32f4xx_it.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/system_stm32f4xx.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Core/Startup/startup_stm32f446vctx.s"

  "${CMAKE_CURRENT_SOURCE_DIR}/Core/tinyusb-src/tusb.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Core/tinyusb-src/common/tusb_fifo.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Core/tinyusb-src/device/usbd.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Core/tinyusb-src/class/audio/audio_device.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Core/tinyusb-src/portable/synopsys/dwc2/dcd_dwc2.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Core/tinyusb-src/portable/synopsys/dwc2/dwc2_common.c"

  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_adc.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_adc_ex.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_cortex.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_dma.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_dma_ex.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_exti.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash_ex.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash_ramfunc.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_gpio.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr_ex.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc_ex.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_sai.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_sai_ex.c"
)

# Add include directories
target_include_directories(${PROJECT_NAME} PRIVATE
  # User defined include directories
)

# Compiler options
target_compile_options(${PROJECT_NAME} PRIVATE
  # User defined compiler options
)

# Add additional defined symbols
target_compile_definitions(${PROJECT_NAME} PRIVATE
  # system_stm32f4xx.c does not include hal_conf.h, so provide the board's
  # actual 8 MHz HSE value to both CMSIS and HAL clock calculations.
  HSE_VALUE=8000000U
)

# Linker options
target_link_options(${PROJECT_NAME} PRIVATE 
  # User defined linker options
)

# Add additional linker search directories
target_link_directories(${PROJECT_NAME} PRIVATE
  # Add additional linker search directories here
)

# Add additional linker libraries
target_link_libraries(${PROJECT_NAME} PRIVATE
  # Add additional linker libraries here
)
