########################################
# BOARD CONFIG
########################################
CONFIG_BOARD_FLASH_SIZE := 2


########################################
# FREERTOS
########################################
CONFIG_FREERTOS_TICKLESS_MODE := 0


########################################
# WIFI / FW CONFIG  (KEEP THIS CLEAN)
########################################

# Enable WiFi
CONFIG_WIFI_ENABLE := 1

# DO NOT disable WiFi
DEFAULT_WIFI_DISABLE := 0
CONF_WIFI_DISABLE := 0

# Required PHY/RF params for WiFi
CONFIG_RFPARAM := 1

# WiFi firmware features
CONFIG_BL_IOT_FW_AP    := 1
CONFIG_BL_IOT_FW_AMPDU := 0
CONFIG_BL_IOT_FW_AMSDU := 0
CONFIG_BL_IOT_FW_P2P   := 0

# WiFi firmware requires PSRAM in most BL602 SDKs
CONF_USER_ENABLE_PSRAM := 1

# Power save RAM (ok)
CONFIG_ENABLE_PSM_RAM := 1


########################################
# FILESYSTEM
########################################
CONFIG_ENABLE_VFS_ROMFS := 1
CONFIG_ENABLE_PSM_EF_SIZE := 16K


########################################
# DISABLE BLUETOOTH COMPLETELY
########################################
CONFIG_BT_ENABLE := 0
CONFIG_BT := 0
CONFIG_BT_CENTRAL := 0
CONFIG_BT_OBSERVER := 0
CONFIG_BT_PERIPHERAL := 0
CONFIG_BT_STACK_CLI := 0
CONFIG_BT_WIFIPROV_SERVER := 0
CONFIG_BLE_STACK_DBG_PRINT := 0
CONFIG_BT_STACK_PTS := 0


########################################
# DISABLE OTHER FEATURES
########################################
CONFIG_ENABLE_CAMERA := 0
CONFIG_ENABLE_BLSYNC := 0
CONFIG_ENABLE_ACP := 0


########################################
# LOGGING
########################################
LOG_ENABLED_COMPONENTS := blog_testc hal_drv loopset looprt bloop
