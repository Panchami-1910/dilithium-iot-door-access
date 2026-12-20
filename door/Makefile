#
# Project basic config
#
PROJECT_NAME := suas_app_DOOR
PROJECT_PATH := $(abspath .)
PROJECT_BOARD := evb

# Professor-provided toolchain (DO NOT CHANGE)
CONFIG_TOOLPREFIX := $(BL60X_SDK_PATH)/toolchain/compiler/bin/riscv32-unknown-elf-
export CONFIG_TOOLPREFIX
export PROJECT_PATH PROJECT_BOARD

# Project configuration
-include ./proj_config.mk

#
# SDK path detection
#
ifeq ($(origin BL60X_SDK_PATH), undefined)
BL60X_SDK_PATH_GUESS ?= $(shell pwd)
BL60X_SDK_PATH ?= $(BL60X_SDK_PATH_GUESS)/../..
$(info ****** Please SET BL60X_SDK_PATH ******)
$(info ****** Trying SDK PATH [$(BL60X_SDK_PATH)])
endif

#
# Component groups
#
COMPONENTS_NETWORK := sntp dns_server
COMPONENTS_BLSYS   := bltime blfdt blmtd blota bloop loopadc looprt loopset
COMPONENTS_VFS     := romfs

#
# Compiler flags
#
CFLAGS += -DCONFIG_MBED_WITH_FS_IO

#
# ===== REQUIRED COMPONENTS (ORDER MATTERS) =====
#
INCLUDE_COMPONENTS += \
    freertos \
    bl602 \
    bl602_std \
    bl602_wifi \
    bl602_wifidrv \
    hal_drv \
    lwip \
    lwip_dhcpd \
    mbedtls-bl602 \
    vfs \
    yloop \
    utils \
    cli \
    httpc \
    netutils \
    blog \
    blog_testc \
    easyflash4 \
    $(COMPONENTS_NETWORK) \
    $(COMPONENTS_BLSYS) \
    $(COMPONENTS_VFS) \
    $(PROJECT_NAME)

#
# ===== WiFi firmware MUST be enabled =====
#

PROJECT_FLAGS += -DCONFIG_RFPARAM=1

#
# Build system
#
include $(BL60X_SDK_PATH)/make_scripts_riscv/project.mk
