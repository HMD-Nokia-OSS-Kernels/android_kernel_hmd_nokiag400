#
# Makefile for the Omnivision TCM touchscreen driver.
#

# Each configuration option enables a list of files.

obj-$(CONFIG_TOUCHSCREEN_OMNIVISION_TCM_I2C) += omnivision_tcm_i2c.o
obj-$(CONFIG_TOUCHSCREEN_OMNIVISION_TCM_CORE) += omnivision_tcm_core_module.o 
omnivision_tcm_core_module-objs := omnivision_tcm_core.o omnivision_tcm_touch.o  omnivision_tcm_device.o omnivision_tcm_zeroflash.o \
					omnivision_tcm_reflash.o omnivision_tcm_testing.o omnivision_tcm_recovery.o omnivision_tcm_diagnostics.o omnivision_tcm_spi.o omnivision_tcm_csv_parser.o
ifneq ($(filter y, $(CONFIG_HQ_NON_GKI)),)
  ccflags-y += -DHQ_NON_GKI
endif

