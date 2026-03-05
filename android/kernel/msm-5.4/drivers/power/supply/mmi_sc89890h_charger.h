/* SPDX-License-Identifier: GPL-2.0-only */
// sc89890h Charger Driver
// Copyright (C) 2021 South Chip Incorporated - http://www.sg-micro.com

#ifndef __MMI_SC89890H_CHARGER_H__
#define __MMI_SC89890H_CHARGER_H__

#include <linux/i2c.h>

#define SC89890H_MANUFACTURER       "SouthChip"

//#define  SC89890H_1P0

#define SC89890H_NAME               "sc89890h"

/*define register*/
#define SC89890H_CHRG_INPUT_CONTROL     0x00
#define SC89890H_HIZ_EN                 BIT(7)

#define SC89890H_EN_LIM_MASK            BIT(6)
#define SC89890H_EN_LIM_ENABLE          BIT(6)
#define SC89890H_EN_LIM_DISABLE         0

#define SC89890H_IINDPM_MASK            GENMASK(5, 0)
#define SC89890H_IINDPM_SHIFT           0
#define SC89890H_IINDPM_BASE            100000
#define SC89890H_IINDPM_LSB             50000
#define SC89890H_IINDPM_DEF_uA          500000
#define SC89890H_IINDPM_I_MAX_uA        3250000
#define SC89890H_IINDPM_I_MIN_uA        100000

#define SC89890H_CHRG_DPDM_CONTROL1     0x01
#define SC89890H_DP_VSEL_MASK       GENMASK(7, 5)
#define SC89890H_DM_VSEL_MASK       GENMASK(4, 2)


#define SC89890H_CHRG_DPDM_CONTROL2     0x02

#define SC89890H_HVDCP_EN_SHIF			3
#define SC89890H_HVDCP_EN_MASK			BIT(3)
#define SC89890H_HVDCP_ENABLE			1
#define SC89890H_HVDCP_DISABLE			0


#define SC89890H_FORCE_DPDM_SHIFT 		 1
#define SC89890H_FORCE_DPDM_MASK		BIT(1)
#define SC89890H_FORCE_DETECT			 1


#define SC89890H_CHRG_SYSTEM_CONTROL1   0x03
#define SC89890H_WDT_RST_MASK           BIT(6)

#define SC89890H_CHRG_OTG_EN_MASK       BIT(5)
#define SC89890H_CHRG_OTG_EN_SHIFT      5
#define SC89890H_CHRG_OTG_ENABLE        1
#define SC89890H_CHRG_OTG_DISABLE       0

#define SC89890H_CHRG_CHG_EN_MASK       BIT(4)
#define SC89890H_CHRG_CHG_EN_SHIFT      4
#define SC89890H_CHRG_CHG_ENABLE        1
#define SC89890H_CHRG_CHG_DISABLE       0

#define SC89890H_SYS_MIN_MASK           GENMASK(3, 1)
#define SC89890H_SYS_MIN_SHIFT          1
#define SC89890H_SYS_MIN_2P6V           0
#define SC89890H_SYS_MIN_2P8V           1
#define SC89890H_SYS_MIN_3P0V           2
#define SC89890H_SYS_MIN_3P2V           3
#define SC89890H_SYS_MIN_3P4V           4
#define SC89890H_SYS_MIN_3P5V           5
#define SC89890H_SYS_MIN_3P6V           6
#define SC89890H_SYS_MIN_3P7V           7

#define SC89890H_CHRG_ICC               0x04
#define SC89890H_ICHRG_CUR_MASK         GENMASK(6, 0)
#define SC89890H_ICHRG_CUR_SHIFT        0
#define SC89890H_ICHRG_CUR_BASE         0
#define SC89890H_ICHRG_CUR_LSB          60000
#define SC89890H_ICHRG_I_DEF_uA			2040000
#define SC89890H_ICHRG_I_MAX_uA         5040000

#define SC89890H_CHRG_ITC_ITERM         0x05
#define SC89890H_PRECHRG_CUR_MASK       GENMASK(7, 4)
#define SC89890H_PRECHRG_CUR_SHIFT      4
#define SC89890H_PRECHRG_CUR_BASE       60000
#define SC89890H_PRECHRG_CUR_LSB        60000
#define SC89890H_PRECHRG_I_DEF_uA       360000

#define SC89890H_TERMCHRG_CUR_MASK      GENMASK(3, 0)
#define SC89890H_TERMCHRG_CUR_SHIFT     0
#define SC89890H_TERMCHRG_CUR_BASE      30000
#define SC89890H_TERMCHRG_CUR_LSB       60000
#define SC89890H_TERMCHRG_I_DEF_uA      270000

#define SC89890H_CHRG_VBAT_REG          0x06
#define SC89890H_VBATREG_V_MASK         GENMASK(7, 2)
#define SC89890H_VBATREG_V_SHIFT        2
#define SC89890H_VBATREG_V_BASE         3840000
#define SC89890H_VBATREG_V_LSB          16000
#define SC89890H_VREG_V_DEF_uV          4448000
#define SC89890H_VREG_V_MAX_uV          4848000
#define SC89890H_VREG_V_HIGH_TEMP		4192000

#define SC89890H_VRECHRG_MASK           BIT(0)
#define SC89890H_VRECHRG_BASE           100
#define SC89890H_VRECHRG_LSB            100


#define SC89890H_CHRG_SYSTEM_CONTROL2   0x07
#define SC89890H_TERM_EN                BIT(7)

#define SC89890H_WDT_TIMER_MASK         GENMASK(5, 4)
#define SC89890H_WDT_TIMER_DISABLE      0
#define SC89890H_WDT_TIMER_40S          1
#define SC89890H_WDT_TIMER_80S          2
#define SC89890H_WDT_TIMER_160S         3

#define SC89890H_CHRG_TREG              0x08


#define SC89890H_CHRG_SYSTEM_CONTROL3   0x09


#define SC89890H_CHRG_BOOST_CONTROL     0x0A
#define SC89890H_CHRG_BOOST_V_MASK      GENMASK(7, 4)
#define SC89890H_CHRG_BOOST_V_SHIFT     4
#define SC89890H_CHRG_BOOST_V_BASE      3900000
#define SC89890H_CHRG_BOOST_V_LSB       100000

#define SC89890H_CHRG_BOOST_I_MASK      GENMASK(2, 0)
#define SC89890H_CHRG_BOOST_I_SHIFT     0
#define SC89890H_CHRG_BOOST_I_500       0
#define SC89890H_CHRG_BOOST_I_750       1
#define SC89890H_CHRG_BOOST_I_1200      2
#define SC89890H_CHRG_BOOST_I_1400      3
#define SC89890H_CHRG_BOOST_I_1650      4
#define SC89890H_CHRG_BOOST_I_1875      5
#define SC89890H_CHRG_BOOST_I_2150      6
#define SC89890H_CHRG_BOOST_I_2450      7


#define SC89890H_CHRG_STAT1             0x0B
#define SC89890H_CHRG_VBUS_STAT_MASK    GENMASK(7, 5)
#define SC89890H_NOT_CHRGING	        0
#define SC89890H_USB_SDP		        BIT(5)
#define SC89890H_USB_CDP		        BIT(6)
#define SC89890H_USB_DCP		        (BIT(5) | BIT(6))
#define SC89890H_USB_HVDCP		        BIT(7)
#define SC89890H_UNKNOWN	            (BIT(7) | BIT(5))
#define SC89890H_NON_STANDARD	        (BIT(7) | BIT(6))
#define SC89890H_OTG_MODE	            (BIT(7) | BIT(6) | BIT(5))

#define SC89890H_CHRG_STAT_MASK         GENMASK(4, 3)
#define SC89890H_PRECHRG                BIT(3)
#define SC89890H_FAST_CHRG              BIT(4)
#define SC89890H_TERM_CHRG              (BIT(3)| BIT(4))
#define SC89890H_CHRG_PG_STAT           BIT(2)
#define SC89890H_CHRG_VSYS_STAT         BIT(0)

#define SC89890H_CHRG_STAT2             0x0C
#define SC89890H_NTC_FAULT_MASK         GENMASK(2, 0)
#define SC89890H_TEMP_NORMAL            0
#define SC89890H_TEMP_WARM              BIT(1)
#define SC89890H_TEMP_COOL              (BIT(0) | BIT(1))
#define SC89890H_TEMP_COLD              (BIT(0) | BIT(3))
#define SC89890H_TEMP_HOT               (BIT(2) | BIT(3))

#define SC89890H_CHRG_VIMDPM            0x0D
#define SC89890H_VINDPM_MASK            GENMASK(6, 0)
#define SC89890H_VINDPM_SHIFT           0
#define SC89890H_VINDPM_BASE            2600000
#define SC89890H_VINDPM_LSB             100000
#define SC89890H_VINDPM_DEF_uV          4400000
#define SC89890H_VINDPM_V_MAX_uV        15300000
#define SC89890H_VINDPM_V_MIN_uV        3900000


#define SC89890H_CHRG_STAT3             0x0E
#define SC89890H_THERMAL_STATE_MASK     BIT(7)

#define SC89890H_CHRG_STAT4             0x0F

#define SC89890H_CHRG_STAT5             0x10

#define SC89890H_CHRG_STAT6             0x11
#define SC89890H_VBUS_GOOD              BIT(7)

#define SC89890H_VBUS_ADC_MASK          GENMASK(6, 0)
#define SC89890H_VBUS_ADC_BASE          2600
#define SC89890H_VBUS_ADC_LSB           100


#define SC89890H_CHRG_STAT7             0x12
#define SC89890H_IBUS_ADC_MASK          GENMASK(6, 0)
#define SC89890H_IBUS_ADC_BASE          0
#define SC89890H_IBUS_ADC_LSB           50


#define SC89890H_CHRG_STAT8             0x13

#define SC89890H_CHRG_PN                0x14
#define SC89890H_REG_RST_MASK           BIT(7)
#define SC89890H_REG_RST_RESET          BIT(7)

#define SC89890H_PN_MASK                GENMASK(5, 3)
#define SC89890H_PN_ID                  BIT(5)

#define SC89890H_DBG1                   0x7D

#define SC89890H_CHRG_SC1               0x83

#define SC89890H_CHRG_DPDM3             0x88
#define SC89890H_INPUT_DET_DONE         BIT(3)

#define SC89890H_IINDPM_INT_MASK        BIT(5)


#ifdef SC89890H_1P0
#define SC89890H_DBG2                   0x7E
#define SC89890H_DBG3                   0x82
#define SC89890H_DBG4                   0x85
#define SC89890H_DBG5                   0x90
#endif

/* customer define jeita paramter */
#define JEITA_TEMP_ABOVE_T4_CV	0
#define JEITA_TEMP_T3_TO_T4_CV	4100000
#define JEITA_TEMP_T2_TO_T3_CV	4350000
#define JEITA_TEMP_T1_TO_T2_CV	4350000
#define JEITA_TEMP_T0_TO_T1_CV	0
#define JEITA_TEMP_BELOW_T0_CV	0

#define JEITA_TEMP_ABOVE_T4_CC_CURRENT	0
#define JEITA_TEMP_T3_TO_T4_CC_CURRENT	1000000
#define JEITA_TEMP_T2_TO_T3_CC_CURRENT	2400000
#define JEITA_TEMP_T1_TO_T2_CC_CURRENT	2000000
#define JEITA_TEMP_T0_TO_T1_CC_CURRENT	0
#define JEITA_TEMP_BELOW_T0_CC_CURRENT	0

#define TEMP_T4_THRES  50
#define TEMP_T4_THRES_MINUS_X_DEGREE 47
#define TEMP_T3_THRES  45
#define TEMP_T3_THRES_MINUS_X_DEGREE 39
#define TEMP_T2_THRES  20
#define TEMP_T2_THRES_PLUS_X_DEGREE 16
#define TEMP_T1_THRES  0
#define TEMP_T1_THRES_PLUS_X_DEGREE 6
#define TEMP_T0_THRES  0
#define TEMP_T0_THRES_PLUS_X_DEGREE  0
#define TEMP_NEG_10_THRES 0

/*****add by custom***********/
#define REG_RST BIT(7)
#define IINDPM_INT_MASK BIT(0)
#define VINDPM_INT_MASK BIT(1)
#define IINDET_EN_MASK BIT(7)
#define IINDET_EN BIT(7)

static const unsigned int sc89890h_extcon_cable[] = {
	EXTCON_USB,
	EXTCON_USB_HOST,
	EXTCON_NONE,
};

struct sc89890h_init_data {
	u32 ichg;	/* charge current		*/
	u32 ilim;	/* input current		*/
	u32 vreg;	/* regulation voltage		*/
	u32 iterm;	/* termination current		*/
	u32 iprechg;	/* precharge current		*/
	u32 vlim;	/* minimum system voltage limit */
	u32 max_ichg;
	u32 max_vreg;
};

struct sc89890h_state {
	bool vsys_stat;
	bool therm_stat;
	bool online;	
	u8 chrg_stat;
	u8 vbus_status;

	bool chrg_en;
	bool hiz_en;
	bool term_en;
	bool vbus_gd;
	u8 chrg_type;
	u8 health;
	u8 chrg_fault;
	u8 ntc_fault;
    int vbus_adc;
    int ibus_adc;
};

struct sc89890h_jeita {
	int jeita_temp_above_t4_cv;
	int jeita_temp_t3_to_t4_cv;
	int jeita_temp_t2_to_t3_cv;
	int jeita_temp_t1_to_t2_cv;
	int jeita_temp_t0_to_t1_cv;
	int jeita_temp_below_t0_cv;
	int jeita_temp_above_t4_cc_current;
	int jeita_temp_t3_to_t4_cc_current;
	int jeita_temp_t2_to_t3_cc_current;
	int jeita_temp_t1_to_t2_cc_current;
	int jeita_temp_below_t0_cc_current;
	int temp_t4_thres;
	int temp_t4_thres_minus_x_degree;
	int temp_t3_thres;
	int temp_t3_thres_minus_x_degree;
	int temp_t2_thres;
	int temp_t2_thres_plus_x_degree;
	int temp_t1_thres;
	int temp_t1_thres_plus_x_degree;
	int temp_t0_thres;
	int temp_t0_thres_plus_x_degree;
	int temp_neg_10_thres;
};

struct sc89890h_device {
	struct i2c_client *client;
	struct device *dev;
	struct power_supply *charger;	
	struct power_supply *usb;
	struct power_supply *ac;
	struct mutex lock;
	struct mutex i2c_rw_lock;

	struct usb_phy *usb2_phy;
	struct usb_phy *usb3_phy;
	struct notifier_block usb_nb;
	struct work_struct usb_work;
	unsigned long usb_event;
	struct regmap *regmap;

	char model_name[I2C_NAME_SIZE];
	int device_id;

	struct sc89890h_init_data init_data;
	struct sc89890h_state state;
	u32 watchdog_timer;
	#if defined(CONFIG_MTK_GAUGE_VERSION) && (CONFIG_MTK_GAUGE_VERSION == 30)
	struct charger_device *chg_dev;
	#endif
	struct regulator_dev *otg_rdev;

	struct delayed_work charge_detect_delayed_work;
	struct delayed_work charge_monitor_work;

	struct delayed_work demo_mode_monitor_work;

	struct notifier_block pm_nb;
	bool sc89890h_suspend_flag;

	struct wakeup_source *charger_wakelock;
	bool enable_sw_jeita;
	struct sc89890h_jeita data;

	/* extcon for VBUS / ID notification to USB for uUSB */
	struct extcon_dev	*extcon;
	struct work_struct init_work;
};

#endif /* _MMI_SC89890H_CHARGER_H__ */
