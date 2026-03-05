
#
# Options:
# 0 - FF_LOG_LEVEL_ALL, All
# 1 - FF_LOG_LEVEL_VBS, Verbose
# 2 - FF_LOG_LEVEL_DBG, Debug
# 3 - FF_LOG_LEVEL_INF, Info
# 4 - FF_LOG_LEVEL_WRN, Warning
# 5 - FF_LOG_LEVEL_ERR, Error
ccflags-y += -D__FF_EARLY_LOG_LEVEL=2

ifneq ($(filter y, $(CONFIG_HQ_NON_GKI)),)
        ccflags-y += -DHQ_NON_GKI
endif

# Source files.
obj-$(CONFIG_FPS_FOCALTECH)  += ff_ctl.o


