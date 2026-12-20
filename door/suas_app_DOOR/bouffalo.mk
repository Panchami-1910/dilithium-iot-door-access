# suas_app_DOOR component makefile

# include paths
COMPONENT_ADD_INCLUDEDIRS += .
COMPONENT_ADD_INCLUDEDIRS += dilithium

# tell SDK to also compile sources from these dirs
COMPONENT_SRCDIRS += .
COMPONENT_SRCDIRS += dilithium

# your app sources
COMPONENT_SRCS += main.c
COMPONENT_SRCS += door_app.c
COMPONENT_SRCS += door_udp.c
COMPONENT_SRCS += gateway_pk.c
COMPONENT_SRCS += rc522.c
COMPONENT_SRCS += servo.c

# compile ALL dilithium/*.c automatically
COMPONENT_SRCS += $(notdir $(wildcard dilithium/*.c))
