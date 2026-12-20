# # suas_app_GATEWAY component makefile

# COMPONENT_ADD_INCLUDEDIRS += .
# COMPONENT_ADD_INCLUDEDIRS += dilithium

# COMPONENT_SRCS += main.c
# COMPONENT_SRCS += aws_iot_main.c
# COMPONENT_SRCS += coex_debug.c
# COMPONENT_SRCS += static_cfg_stub.c
# COMPONENT_SRCS += wifi_prov_api.c

# # compile all c files in dilithium/
# COMPONENT_SRCS += dilithium/sign.c
# COMPONENT_SRCS += dilithium/packing.c
# COMPONENT_SRCS += dilithium/poly.c
# COMPONENT_SRCS += dilithium/polyvec.c
# COMPONENT_SRCS += dilithium/ntt.c
# COMPONENT_SRCS += dilithium/reduce.c
# COMPONENT_SRCS += dilithium/rounding.c
# COMPONENT_SRCS += dilithium/symmetric-shake.c
# COMPONENT_SRCS += dilithium/randombytes.c
# COMPONENT_SRCS += dilithium/fips202.c

# suas_app_GATEWAY component makefile

# include paths
COMPONENT_ADD_INCLUDEDIRS += .
COMPONENT_ADD_INCLUDEDIRS += dilithium

# tell SDK to also compile sources from these dirs
COMPONENT_SRCDIRS += .
COMPONENT_SRCDIRS += dilithium

# your app sources
COMPONENT_SRCS += main.c
COMPONENT_SRCS += aws_iot_main.c
COMPONENT_SRCS += coex_debug.c
COMPONENT_SRCS += static_cfg_stub.c
COMPONENT_SRCS += wifi_prov_api.c

# compile ALL dilithium/*.c automatically
COMPONENT_SRCS += $(notdir $(wildcard dilithium/*.c))

