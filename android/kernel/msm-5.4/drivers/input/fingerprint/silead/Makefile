#
# Makefile for kernel Silead Fingerprint drivers.
#

ifdef CONFIG_ARCH_MSM
	 ccflags-y += -DBSP_SIL_PLAT_QCOM
endif

ifdef CONFIG_ARCH_QCOM
	 ccflags-y += -DBSP_SIL_PLAT_QCOM
endif

ifdef CONFIG_ARCH_SPRD
	 ccflags-y += -DBSP_SIL_PLAT_SPRD
endif

ifneq ($(filter y, $(CONFIG_HQ_NON_GKI)),)
        ccflags-y += -DHQ_NON_GKI
endif
ccflags-y += -DCONFIG_SILEAD_FP_PLATFORM
obj-$(CONFIG_SILEAD_FP)     += silead_fp.o


