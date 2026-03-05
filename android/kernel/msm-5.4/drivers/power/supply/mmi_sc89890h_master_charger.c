// SPDX-License-Identifier: GPL-2.0
// SC89890H driver version 2021-08-05-002
// Copyright (C) 2021 Texas Instruments Incorporated - http://www.sg-micro.com

#include <linux/module.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/types.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <linux/usb/phy.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>
#include <linux/regulator/machine.h>
#include <linux/extcon-provider.h>

#include <linux/acpi.h>
#include <linux/gpio.h>
#include <linux/of_gpio.h>

#include "mmi_sc89890h_charger.h"
#include "mmi_charger.h"

#include "debug_log.h"


static bool otg_status = false;


#define SC89890H_CUSTOM
// #define SC89890H_MASTER_ENABLE_IRQ

#ifdef SC89890H_CUSTOM

static bool sc89890h_master_dpdm_detect_is_done(struct sc89890h_device * sc);
static int sc89890h_master_get_state(struct sc89890h_device *sc,struct sc89890h_state *state);
extern int charger_load_status;


static struct sc89890h_device *static_sc;

#endif

static int sc89890h_hw_chipid_detect(struct sc89890h_device *sc);
static void sc89890h_master_dump_register(struct sc89890h_device * sc);
extern void regualator_ops_for_charger(bool enable);

static struct power_supply_desc sc89890h_power_supply_desc;
static struct power_supply_desc sc89890h_usb_psy_desc;
static struct reg_default sc89890h_reg_defs[] = {
    {SC89890H_CHRG_INPUT_CONTROL,     0x48},
    {SC89890H_CHRG_DPDM_CONTROL1,     0x01},
    {SC89890H_CHRG_DPDM_CONTROL2,     0x31},
    {SC89890H_CHRG_SYSTEM_CONTROL1,   0x32},
    {SC89890H_CHRG_ICC,               0x22},
    {SC89890H_CHRG_ITC_ITERM,         0x14},
    {SC89890H_CHRG_VBAT_REG,          0x5E},
    {SC89890H_CHRG_SYSTEM_CONTROL2,   0x9D},
    {SC89890H_CHRG_TREG,              0x03},
    {SC89890H_CHRG_SYSTEM_CONTROL3,   0x44},
    {SC89890H_CHRG_BOOST_CONTROL,     0xB3},
    {SC89890H_CHRG_STAT1,             0x00},
    {SC89890H_CHRG_STAT2,             0x00},
    {SC89890H_CHRG_VIMDPM,            0x12},
    {SC89890H_CHRG_STAT3,             0x00},
    {SC89890H_CHRG_STAT4,             0x00},
    {SC89890H_CHRG_STAT5,             0x00},
    {SC89890H_CHRG_STAT6,             0x00},
    {SC89890H_CHRG_STAT7,             0x00},
    {SC89890H_CHRG_STAT8,             0x00},
    {SC89890H_CHRG_PN,                0x40},
};

enum SC89890H_VREG_FT {
	VREG_FT_DISABLE,
	VREG_FT_UP_8mV,
	VREG_FT_DN_8mV,
	VREG_FT_DN_16mV,	
};

enum power_supply_usb_type sc89890h_master_usb_type[] = {	
	POWER_SUPPLY_USB_TYPE_UNKNOWN,
	POWER_SUPPLY_USB_TYPE_SDP,
	POWER_SUPPLY_USB_TYPE_DCP,
	POWER_SUPPLY_USB_TYPE_CDP,
};

static int sc89890h_test(struct sc89890h_device *sc)
{
    regmap_write(sc->regmap, SC89890H_DBG1, 0x48);
    regmap_write(sc->regmap, SC89890H_DBG1, 0x54);
    regmap_write(sc->regmap, SC89890H_DBG1, 0x53);
    regmap_write(sc->regmap, SC89890H_DBG1, 0x38);

	return 0;
};

static int sc89890h_master_usb_notifier(struct notifier_block *nb, unsigned long val,
				void *priv)
{
	struct sc89890h_device *sc =
			container_of(nb, struct sc89890h_device, usb_nb);

	sc->usb_event = val;

	queue_work(system_power_efficient_wq, &sc->usb_work);

	return NOTIFY_OK;
}

static void sc89890h_master_usb_work(struct work_struct *data)
{
	struct sc89890h_device *sc =
			container_of(data, struct sc89890h_device, usb_work);

	switch (sc->usb_event) {
	case USB_EVENT_ID:
		break;

	case USB_EVENT_NONE:
		power_supply_changed(sc->charger);
		break;
	}

	dev_err(sc->dev, "Error switching to charger mode.\n");
	return;
}

static int sc89890h_get_term_curr(struct sc89890h_device *sc)
{
	int ret;
	int reg_val;
	int offset = SC89890H_TERMCHRG_CUR_BASE;

	ret = regmap_read(sc->regmap, SC89890H_CHRG_ITC_ITERM, &reg_val);
	if (ret)
		return ret;

	reg_val &= SC89890H_TERMCHRG_CUR_MASK;
	reg_val = reg_val * SC89890H_TERMCHRG_CUR_LSB + offset;
	return reg_val;
}

static int sc89890h_get_prechrg_curr(struct sc89890h_device *sc)
{
	int ret;
	int reg_val;
	int offset = SC89890H_PRECHRG_CUR_BASE;

	ret = regmap_read(sc->regmap, SC89890H_CHRG_ITC_ITERM, &reg_val);
	if (ret)
		return ret;

	reg_val = (reg_val&SC89890H_PRECHRG_CUR_MASK)>>4;
	reg_val = reg_val * SC89890H_PRECHRG_CUR_LSB + offset;
	return reg_val;
}

static int sc89890h_get_ichg_curr(struct sc89890h_device *sc)
{
	int ret;
	int ichg;

	ret = regmap_read(sc->regmap, SC89890H_CHRG_ICC, &ichg);
	if (ret)
		return ret;	

	ichg &= SC89890H_ICHRG_CUR_MASK;

	return (ichg * SC89890H_ICHRG_CUR_LSB + SC89890H_ICHRG_CUR_BASE);
}


static int sc89890h_ilim_enable(struct sc89890h_device *sc, bool en_lim)
{
	return regmap_update_bits(sc->regmap, SC89890H_CHRG_INPUT_CONTROL,
				  SC89890H_EN_LIM_MASK, en_lim ? SC89890H_EN_LIM_ENABLE : SC89890H_EN_LIM_DISABLE);
}

static int sc89890h_hvdcp_en(struct sc89890h_device *sc, bool en)
{
	if ( en )
		return regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL2,
			SC89890H_HVDCP_EN_MASK, SC89890H_HVDCP_ENABLE << SC89890H_HVDCP_EN_SHIF);
	return regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL2,
		SC89890H_HVDCP_EN_MASK, SC89890H_HVDCP_DISABLE << SC89890H_HVDCP_EN_SHIF);
}

static int sc89890h_rerun_apsd(struct sc89890h_device *sc)
{

	if(sc->state.chrg_type == 0x80) {

		regmap_write(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1, 0x45);
		msleep(30);
		regmap_write(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1, 0x25);
		msleep(30);
		//M_SC_LOGE("rerun success!\n");
	}
	return regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL2,
		SC89890H_FORCE_DPDM_MASK, SC89890H_FORCE_DETECT << SC89890H_FORCE_DPDM_SHIFT);
}


static int sc89890h_set_term_curr(struct sc89890h_device *sc, int term_current)
{
	int reg_val;

	if (term_current < SC89890H_TERMCHRG_CUR_BASE)
		term_current = SC89890H_TERMCHRG_CUR_BASE;

	reg_val = 
        (term_current - SC89890H_TERMCHRG_CUR_BASE) / SC89890H_TERMCHRG_CUR_LSB;

	return regmap_update_bits(sc->regmap, SC89890H_CHRG_ITC_ITERM,
			SC89890H_TERMCHRG_CUR_MASK, reg_val << SC89890H_TERMCHRG_CUR_SHIFT);
}

static int sc89890h_set_prechrg_curr(struct sc89890h_device *sc, int pre_current)
{
	int reg_val;
	
	if (pre_current < SC89890H_PRECHRG_CUR_BASE)
		pre_current = SC89890H_PRECHRG_CUR_BASE;

	reg_val = 
        (pre_current - SC89890H_PRECHRG_CUR_BASE) / SC89890H_PRECHRG_CUR_LSB;
	reg_val <<= SC89890H_PRECHRG_CUR_SHIFT;
	return regmap_update_bits(sc->regmap, SC89890H_CHRG_ITC_ITERM,
				  SC89890H_PRECHRG_CUR_MASK, reg_val);
}

static int sc89890h_set_ichrg_curr(struct sc89890h_device *sc, int chrg_curr)
{
	int ret;
	int reg_val;

	if (chrg_curr < SC89890H_ICHRG_CUR_BASE)
		chrg_curr = SC89890H_ICHRG_CUR_BASE;
	else if ( chrg_curr > sc->init_data.max_ichg)
		chrg_curr = sc->init_data.max_ichg;

	reg_val = chrg_curr / SC89890H_ICHRG_CUR_LSB;

	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_ICC,
				  SC89890H_ICHRG_CUR_MASK, reg_val);
	
	return ret;
}

static int sc89890h_set_chrg_volt(struct sc89890h_device *sc, int chrg_volt)
{
	int ret;
	int reg_val;

	if (chrg_volt < SC89890H_VBATREG_V_BASE)
		chrg_volt = SC89890H_VBATREG_V_BASE;
	else if (chrg_volt > sc->init_data.max_vreg)
		chrg_volt = sc->init_data.max_vreg;
	
	
	reg_val = (chrg_volt-SC89890H_VBATREG_V_BASE) / SC89890H_VBATREG_V_LSB;
	reg_val <<= SC89890H_VBATREG_V_SHIFT;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_VBAT_REG,
				  SC89890H_VBATREG_V_MASK, reg_val);

	return ret;
}

static int sc89890h_get_chrg_volt(struct sc89890h_device *sc)
{
	int ret;
	int vreg_val, chrg_volt = 4352000;

	ret = regmap_read(sc->regmap, SC89890H_CHRG_VBAT_REG, &vreg_val);
	if (ret)
		return ret;

	vreg_val = (vreg_val & SC89890H_VBATREG_V_MASK)>>3;

	if (15 == vreg_val)
		chrg_volt = 4352000; //default
	else if (vreg_val < 25)	
		chrg_volt = vreg_val*SC89890H_VBATREG_V_LSB + SC89890H_VBATREG_V_BASE;	

	return chrg_volt;
}
#if 0
int sc89890h_set_vbus_5v(struct sc89890h_device *sc)
{
	int ret;
	int dp_val, dm_val;

	//dp and dm connected,dp 0.6V dm 0.6V
    dp_val = 0x2<<5;
    ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DP_VSEL_MASK, dp_val); //dp 0.6V
    if (ret)
        return ret;

	dm_val = 0x2<<2;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 0.6V
    if (ret)
        return ret;
    mdelay(1500);

	dm_val = 0x1<<2;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 0V
	mdelay(1);
	// dp 0.6v and dm hiz out 5V
	dp_val = 0;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DP_VSEL_MASK, dp_val); //dp 3.3v
	if (ret)
		return ret;
	//mdelay(1250);

	dm_val = 0x2<<2;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 0.6v

	return ret;
}
EXPORT_SYMBOL(sc89890h_set_vbus_5v);
#endif
static int sc89890h_enable_qc20_hvdcp_9v(struct sc89890h_device *sc)
{
#if 0
	int ret;
	int dp_val, dm_val;

	//dp and dm connected,dp 0.6V dm 0.6V
    dp_val = 0x2<<3;
    ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DP_VSEL_MASK, dp_val); //dp 0.6V
    if (ret)
        return ret;

	dm_val = 0x2<<1;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 0.6V
    if (ret)
        return ret;
    mdelay(1000);

	dm_val = 0x2;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 0V
	mdelay(1);
	// dp 3.3v and dm 0.6v out 9V
	dp_val = SC89890H_DP_VSEL_MASK;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DP_VSEL_MASK, dp_val); //dp 3.3v
	if (ret)
		return ret;
	//mdelay(1250);

	dm_val = 0x2<<1;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 0.6v
#endif
	return regmap_write(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1, 0xC9);
}


static int sc89890h_enable_qc20_hvdcp_12v(struct sc89890h_device *sc)
{
	int ret;
	int dp_val, dm_val;

	//dp and dm connected,dp 0.6V dm 0.6V
    dp_val = 0x2<<3;
    ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DP_VSEL_MASK, dp_val); //dp 0.6V
    if (ret)
        return ret;

	dm_val = 0x2<<1;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 0.6V
    if (ret)
        return ret;
    mdelay(1000);

    dm_val = 0x2;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 0V
	mdelay(1);
	// dp 0.6v and dm 0.6v out 12V
	dp_val = 0x2<<3;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DP_VSEL_MASK, dp_val); //dp 0.6v
	if (ret)
		return ret;
	//mdelay(1250);

	dm_val = 0x2<<1;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 0.6v

	return ret;
}

/* step 1. entry QC3.0 mode
   step 2. up or down 200mv
   step 3. retry step 2 */

static int sc89890h_enable_qc30_hvdcp(struct sc89890h_device *sc)
{
	int ret;
	int dp_val, dm_val;

	dp_val = 0x2<<3;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DP_VSEL_MASK, dp_val); //dp 0.6v
	if (ret)
		return ret;

	dm_val = 0x2<<1;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 0.6V
    if (ret)
        return ret;
    mdelay(1000);

	dm_val = 0x2;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 0V
	mdelay(1);

	dm_val = SC89890H_DM_VSEL_MASK;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 3.3v

	return ret;
}

// Must enter 3.0 mode to call ,otherwise cannot step correctly.
static int sc89890h_qc30_step_up_vbus(struct sc89890h_device *sc)
{
	int ret;
	int dp_val;

	//  dm 3.3v to dm 0.6v  step up 200mV when IC is QC3.0 mode
	dp_val = SC89890H_DP_VSEL_MASK;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DP_VSEL_MASK, dp_val); //dp 3.3v
	if (ret)
		return ret;

	dp_val = 0x2<<3;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DP_VSEL_MASK, dp_val); //dp 0.6v
	if (ret)
		return ret;

	udelay(100);
	return ret;
}

// Must enter 3.0 mode to call ,otherwise cannot step correctly.
static int sc89890h_qc30_step_down_vbus(struct sc89890h_device *sc)
{
	int ret;
	int dm_val;

	// dp 0.6v and dm 0.6v step down 200mV when IC is QC3.0 mode
	dm_val = 0x2<<1;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 0.6V
    if (ret)
        return ret;

	dm_val = SC89890H_DM_VSEL_MASK;
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1,
				  SC89890H_DM_VSEL_MASK, dm_val); //dm 3.3v
	udelay(100);

	return ret;
}

/*
// fine tuning termination voltage,to Improve accuracy
static int sc89890h_vreg_fine_tuning(struct sc89890h_device *sc,enum SC89890H_VREG_FT ft)
{
	int ret;
	int reg_val;

	switch(ft) {
		case VREG_FT_DISABLE:
			reg_val = 0;
			break;

		case VREG_FT_UP_8mV:
			reg_val = SC89890H_VREG_FT_UP_8mV;
			break;

		case VREG_FT_DN_8mV:
			reg_val = SC89890H_VREG_FT_DN_8mV;
			break;

		case VREG_FT_DN_16mV:
			reg_val = SC89890H_VREG_FT_DN_16mV;
			break;

		default:
			reg_val = 0;
			break;
	}
	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_CTRL_f,
				  SC89890H_VREG_FT_MASK, reg_val);
	M_SC_LOGE("%s reg_val:%d\n",__func__,reg_val);

	return ret;
}
*/
static int sc89890h_get_is_charging_done(struct sc89890h_device *sc)
{
	int ret;
	int vlim;

	ret = regmap_read(sc->regmap, SC89890H_CHRG_STAT1, &vlim);
	if (ret)
		return ret;
	vlim = (vlim & SC89890H_CHRG_STAT_MASK)>>3;
	//M_SC_LOGE("vlim = %d\n",vlim);
	return vlim;
}
static int sc89890h_set_input_volt_lim(struct sc89890h_device *sc, int vindpm)
{
	int ret;
	int vlim;

	if (vindpm < SC89890H_VINDPM_BASE) {
        vindpm = SC89890H_VINDPM_BASE;
    }

	vlim = (vindpm - SC89890H_VINDPM_BASE) / SC89890H_VINDPM_LSB;

	vlim <<= SC89890H_VINDPM_SHIFT;

	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_VIMDPM,
				  SC89890H_VINDPM_MASK, vlim);

	return ret;
}

static int sc89890h_get_input_volt_lim(struct sc89890h_device *sc)
{
	int ret;
	int vlim;

	ret = regmap_read(sc->regmap, SC89890H_CHRG_VIMDPM, &vlim);
	if (ret)
		return ret;
	
	vlim = SC89890H_VINDPM_BASE + (vlim & 0x7F) * SC89890H_VINDPM_LSB;
	return vlim;
}

static int sc89890h_set_input_curr_lim(struct sc89890h_device *sc, int iindpm)
{
	int ret;
	int reg_val = 0;	
	
	if (iindpm < SC89890H_IINDPM_BASE) {
        iindpm = SC89890H_IINDPM_BASE;
    }
	
    reg_val = (iindpm - SC89890H_IINDPM_BASE) / SC89890H_IINDPM_LSB;

    reg_val <<= SC89890H_IINDPM_SHIFT;

	return ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_INPUT_CONTROL,
				  SC89890H_IINDPM_MASK, reg_val);
}

static int sc89890h_get_input_curr_lim(struct sc89890h_device *sc)
{
	int ret;	
	int ilim;

	ret = regmap_read(sc->regmap, SC89890H_CHRG_INPUT_CONTROL, &ilim);
	if (ret) {
        return ret;
    }

	ilim = (ilim & SC89890H_IINDPM_MASK) * SC89890H_IINDPM_LSB + SC89890H_IINDPM_BASE;

	return ilim;
}

#if 1
static int sc89890h_set_watchdog_timer(struct sc89890h_device *sc, int time)
{
	int ret;
	u8 reg_val = 0;

	if (time == 0)
		reg_val = SC89890H_WDT_TIMER_DISABLE;
	else if (time == 40)
		reg_val = SC89890H_WDT_TIMER_40S;
	else if (time == 80)
		reg_val = SC89890H_WDT_TIMER_80S;
	else
		reg_val = SC89890H_WDT_TIMER_160S;	

	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL2,
				SC89890H_WDT_TIMER_MASK, reg_val);

	return ret;
}

static int sc89890h_set_wdt_rst(struct sc89890h_device *sc, bool is_rst)
{
	int val = 0;
	
	if (is_rst)
		val = SC89890H_WDT_RST_MASK;
	else
		val = 0;
	return regmap_update_bits(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL1,
				  SC89890H_WDT_RST_MASK, val);	
}
#endif

static int sc89890h_set_vsys_min(struct sc89890h_device *sc, int vsys_min)
{
    int reg_val;

    if (vsys_min == 2600) {
        reg_val = SC89890H_SYS_MIN_2P6V;
    } else if (vsys_min == 2800) {
        reg_val = SC89890H_SYS_MIN_2P8V;
    } else if (vsys_min == 3000) {
        reg_val = SC89890H_SYS_MIN_3P0V;
    } else if (vsys_min == 3200) {
        reg_val = SC89890H_SYS_MIN_3P2V;
    } else if (vsys_min == 3400) {
        reg_val = SC89890H_SYS_MIN_3P4V;
    } else if (vsys_min == 3500) {
        reg_val = SC89890H_SYS_MIN_3P5V;
    } else if (vsys_min == 3600) {
        reg_val = SC89890H_SYS_MIN_3P6V;
    } else {
        reg_val = SC89890H_SYS_MIN_3P7V;
    }

    reg_val <<= SC89890H_SYS_MIN_SHIFT;

    return regmap_update_bits(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL1,
				  SC89890H_SYS_MIN_MASK, reg_val);
}

static int sc89890h_get_vbus(struct sc89890h_device *sc)
{
    int ret;
    int vlim;

    ret = regmap_read(sc->regmap, SC89890H_CHRG_STAT6, &vlim); //read default setting to save
	if (ret){
		M_SC_LOGE("%s read SC89890H_CHRG_STAT6 fail\n",__func__);
		return ret;
	}

    vlim = (vlim & SC89890H_VBUS_ADC_MASK) * SC89890H_VBUS_ADC_LSB + SC89890H_VBUS_ADC_BASE;

    return vlim;
}

static int sc89890h_get_ibus(struct sc89890h_device *sc)
{
    int ret;
    int ilim;

    ret = regmap_read(sc->regmap, SC89890H_CHRG_STAT7, &ilim); //read default setting to save
	if (ret){
		M_SC_LOGE("%s read SC89890H_CHRG_STAT7 fail\n",__func__);
		return ret;
	}

    ilim = (ilim & SC89890H_IBUS_ADC_MASK) * SC89890H_IBUS_ADC_LSB + SC89890H_IBUS_ADC_BASE;
	
    return ilim;
}


static int sc89890h_master_get_state(struct sc89890h_device *sc,
			     struct sc89890h_state *state)
{
	int chrg_stat;
	int fault;
	int chrg_param_0,chrg_param_1,chrg_param_2;
	int ret;
	int vinlim;

	vinlim = sc89890h_get_input_volt_lim(sc);
	sc89890h_set_input_volt_lim(sc, HVDCP_VINDPM_VOL);

	ret = regmap_read(sc->regmap, SC89890H_CHRG_STAT1, &chrg_stat);
	if (ret){
		ret = regmap_read(sc->regmap, SC89890H_CHRG_STAT1, &chrg_stat);
		if (ret){
			M_SC_LOGE("%s read SC89890H_CHRG_STAT1 fail\n",__func__);
			return ret;
		}
	}
	state->chrg_type = chrg_stat & SC89890H_CHRG_VBUS_STAT_MASK;
	state->chrg_stat = chrg_stat & SC89890H_CHRG_STAT_MASK;
	state->online = !!(chrg_stat & SC89890H_CHRG_PG_STAT);
	state->vsys_stat = !!(chrg_stat & SC89890H_CHRG_VSYS_STAT);

	if( state->chrg_type != SC89890H_USB_HVDCP ) {
		sc89890h_set_input_volt_lim(sc, vinlim);
	}
    ret = regmap_read(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL1, &chrg_stat);
	if (ret){
		ret = regmap_read(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL1, &chrg_stat);
		if (ret){
			M_SC_LOGE("%s read SC89890H_CHRG_SYSTEM_CONTROL1 fail\n",__func__);
			return ret;
		}
	}
	state->chrg_en = !!(chrg_stat & SC89890H_CHRG_CHG_EN_MASK);

    ret = regmap_read(sc->regmap, SC89890H_CHRG_STAT3, &chrg_stat);
	if (ret){
		ret = regmap_read(sc->regmap, SC89890H_CHRG_STAT3, &chrg_stat);
		if (ret){
			M_SC_LOGE("%s read SC89890H_CHRG_STAT3 fail\n",__func__);
			return ret;
		}
	}
    state->therm_stat = !!(chrg_stat & SC89890H_THERMAL_STATE_MASK);
	
    state->vbus_adc = sc89890h_get_vbus(sc);
    state->ibus_adc = sc89890h_get_ibus(sc);

	M_SC_LOGE("chrg_type =%x,chrg_stat =%d online = %d vbus = %d ibus = %d\n",
        state->chrg_type,state->chrg_stat,state->online, state->vbus_adc, state->ibus_adc);
	
	ret = regmap_read(sc->regmap, SC89890H_CHRG_STAT2, &fault);
	if (ret){
		M_SC_LOGE("read SC89890H_CHRG_STAT2 fail\n");
		return ret;
	}
	state->chrg_fault = fault;
	state->ntc_fault = fault & SC89890H_NTC_FAULT_MASK;
	state->health = state->ntc_fault;

	if (!!fault){
		M_SC_LOGE("sc_fault =%d\n",fault);
	}


	ret = regmap_read(sc->regmap, SC89890H_CHRG_INPUT_CONTROL, &chrg_param_0);
	if (ret){
		M_SC_LOGE("read SC89890H_CHRG_CTRL_0 fail\n");
		return ret;
	}
	state->hiz_en = !!(chrg_param_0 & SC89890H_HIZ_EN);
	
	ret = regmap_read(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL2, &chrg_param_1);
	if (ret){
		M_SC_LOGE("%s read SC89890H_CHRG_SYSTEM_CONTROL2 fail\n",__func__);
		return ret;
	}
	state->term_en = !!(chrg_param_1 & SC89890H_TERM_EN);
	
	ret = regmap_read(sc->regmap, SC89890H_CHRG_STAT6, &chrg_param_2);
	if (ret){
		M_SC_LOGE("read SC89890H_CHRG_STAT6 fail\n");
		return ret;
	}
	state->vbus_gd = !!(chrg_param_2 & SC89890H_VBUS_GOOD);

	M_SC_LOGE("vbus_gd = %d, hiz = %d",state->vbus_gd,state->hiz_en);

	return 0;
}

static int sc89890h_master_set_hiz_en(struct sc89890h_device *sc, bool hiz_en)
{
	int reg_val;

	dev_notice(sc->dev, "%s:%d", __func__, hiz_en);
	reg_val = hiz_en ? SC89890H_HIZ_EN : 0;

	return regmap_update_bits(sc->regmap, SC89890H_CHRG_INPUT_CONTROL,
				  SC89890H_HIZ_EN, reg_val);
}

int sc89890h_master_enable_charger(struct sc89890h_device *sc)
{
    int ret;
    M_SC_LOGE("\n");
    ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL1, 
                    SC89890H_CHRG_CHG_EN_MASK,
                    SC89890H_CHRG_CHG_ENABLE << SC89890H_CHRG_CHG_EN_SHIFT);
	
    return ret;
}

int sc89890h_master_disable_charger(struct sc89890h_device *sc)
{
    int ret;
    M_SC_LOGE("sc89890h_master_disable_charger\n");
    ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL1, 
                    SC89890H_CHRG_CHG_EN_MASK,
                    SC89890H_CHRG_CHG_DISABLE << SC89890H_CHRG_CHG_EN_SHIFT);
    return ret;
}

float sc89890h_master_get_charger_output_power(struct sc89890h_device *sc)
{
	int vlim;
	int ilim;
	float o_i,o_v;

    vlim = sc89890h_get_vbus(sc);

    ilim = sc89890h_get_ibus(sc);

	o_i = (float)vlim/1000;
	o_v = (float)ilim/1000;
    return o_i * o_v;
}

static int sc89890h_set_vac_ovp(struct sc89890h_device *sc)
{
	return 0;
}

static int sc89890h_set_recharge_volt(struct sc89890h_device *sc, int recharge_volt)
{
	int reg_val;
	dev_notice(sc->dev, "%s:%d", __func__, recharge_volt);
	reg_val = (recharge_volt - SC89890H_VRECHRG_BASE) / SC89890H_VRECHRG_LSB;

	return regmap_update_bits(sc->regmap, SC89890H_CHRG_VBAT_REG,
				  SC89890H_VRECHRG_MASK, reg_val);
}

static int get_charger_type(struct sc89890h_device * sc)
{
	enum power_supply_usb_type usb_type;
	switch(sc->state.chrg_type) {
		case SC89890H_USB_SDP:
			sc89890h_power_supply_desc.type = POWER_SUPPLY_TYPE_USB;
			usb_type = POWER_SUPPLY_USB_TYPE_SDP;
			break;

		case SC89890H_USB_CDP:
			sc89890h_power_supply_desc.type = POWER_SUPPLY_TYPE_USB_CDP;
			usb_type = POWER_SUPPLY_USB_TYPE_CDP;
			break;

		case SC89890H_USB_DCP:
		case SC89890H_USB_HVDCP:
			sc89890h_power_supply_desc.type = POWER_SUPPLY_TYPE_USB_DCP;
			usb_type = POWER_SUPPLY_USB_TYPE_DCP;
			break;

		case SC89890H_NON_STANDARD:
			sc89890h_power_supply_desc.type = POWER_SUPPLY_TYPE_UNKNOWN;
			usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
			break;

		default:
			sc89890h_power_supply_desc.type = POWER_SUPPLY_TYPE_UNKNOWN;
			usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
			break;
	}
	M_SC_LOGE("psy.type:%d,usb_type:%d\n",sc89890h_power_supply_desc.type,usb_type);

	return usb_type;
}

static int sc89890h_master_property_is_writeable(struct power_supply *psy,
					 enum power_supply_property prop)
{
	int ret = -EINVAL;

	switch (prop) {
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		break;	
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		break;	
	case POWER_SUPPLY_PROP_PRECHARGE_CURRENT:
		break;	
	case POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT:
		break;	
//	case POWER_SUPPLY_PROP_CHARGING_ENABLED:
//		break;
	default:
		return -EINVAL;
		break;
	}

	return ret;
}

static int sc89890h_master_charger_set_property(struct power_supply *psy,
		enum power_supply_property prop,
		const union power_supply_propval *val)
{
	struct sc89890h_device *sc = static_sc;
	int ret = -EINVAL;

	switch (prop) {
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		ret = sc89890h_set_input_curr_lim(sc, val->intval);
		break; 
	case POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT:
		ret = sc89890h_set_input_volt_lim(sc, val->intval);
		break;
	default:
		return -EINVAL;
	}

	return ret;
}

static int sc89890h_master_charger_get_property(struct power_supply *psy,
				enum power_supply_property psp,
				union power_supply_propval *val)
{
	struct sc89890h_device *sc = static_sc;
	struct sc89890h_state state;
	int ret = 0;

	mutex_lock(&sc->lock);
	state = sc->state;
	mutex_unlock(&sc->lock);
	if (ret)
		return ret;

	switch (psp) {
	case POWER_SUPPLY_PROP_STATUS:
		if (!state.chrg_type || (state.chrg_type == SC89890H_OTG_MODE)|| state.hiz_en)
			val->intval = POWER_SUPPLY_STATUS_DISCHARGING;
		else if (!state.chrg_stat)
			val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
		else if (state.chrg_stat == SC89890H_TERM_CHRG)
			val->intval = POWER_SUPPLY_STATUS_FULL;
		else
			val->intval = POWER_SUPPLY_STATUS_CHARGING;
		break;
	case POWER_SUPPLY_PROP_CHARGE_TYPE:
		switch (state.chrg_stat) {		
		case SC89890H_PRECHRG:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
			break;
		case SC89890H_FAST_CHRG:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_FAST;
			break;		
		case SC89890H_TERM_CHRG:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
			break;
		case SC89890H_NOT_CHRGING:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_NONE;
			break;
		default:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_UNKNOWN;
			break;
		}
		break;
	case POWER_SUPPLY_PROP_MANUFACTURER:
		val->strval = SC89890H_MANUFACTURER;
		break;

	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = SC89890H_NAME;
		break;

	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = state.online;
		break;
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = state.vbus_gd;
		break;
	case POWER_SUPPLY_PROP_TYPE:
		val->intval = sc89890h_power_supply_desc.type;
		break;
	case POWER_SUPPLY_PROP_USB_TYPE:
		val->intval = get_charger_type(sc);
		break;

	case POWER_SUPPLY_PROP_HEALTH:
		if (state.chrg_fault & 0xF8)
			val->intval = POWER_SUPPLY_HEALTH_OVERVOLTAGE;
		else
			val->intval = POWER_SUPPLY_HEALTH_GOOD;

		switch (state.health) {
		case SC89890H_TEMP_HOT:
			val->intval = POWER_SUPPLY_HEALTH_HOT;
			break;
		case SC89890H_TEMP_WARM:
			val->intval = POWER_SUPPLY_HEALTH_WARM;
			break;
		case SC89890H_TEMP_COOL:
			val->intval = POWER_SUPPLY_HEALTH_COOL;
			break;
		case SC89890H_TEMP_COLD:
			val->intval = POWER_SUPPLY_HEALTH_COLD;
			break;
		}
		break;

	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = state.vbus_adc;
		break;

	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = state.ibus_adc;
		break;

	case POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT:
		ret = sc89890h_get_input_volt_lim(sc);
		if (ret < 0)
			return ret;

		val->intval = ret;
		break;

	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		ret = sc89890h_get_input_curr_lim(sc);
		if (ret < 0)
			return ret;

		val->intval = ret;
		break;

	default:
		return -EINVAL;
		break;
	}

	return ret;
}

#if 0
static bool sc89890h_state_changed(struct sc89890h_device *sc,
				  struct sc89890h_state *new_state)
{
	struct sc89890h_state old_state;

	mutex_lock(&sc->lock);
	old_state = sc->state;
	mutex_unlock(&sc->lock);

	return (old_state.chrg_status != new_state->chrg_status ||
		old_state.chrg_fault != new_state->chrg_fault	||
		old_state.online != new_state->online		||
		old_state.health != new_state->health	||		
		old_state.chrg_type != new_state->chrg_type
		);
}
#endif

/****************************************************************/
/**********************set chg functions ************************/
/****************************************************************/

static int set_sc_charger_master_chrg_hvdcp_en(bool hvdcp_en)
{
	return sc89890h_hvdcp_en(static_sc, hvdcp_en);
}

static int set_sc_charger_master_rerun_apsd(void)
{
	return sc89890h_rerun_apsd(static_sc);
}
static int set_sc_charger_master_enable_charger(void)
{
	return sc89890h_master_enable_charger(static_sc);
}
static int set_sc_charger_master_disable_charger(void)
{
	return sc89890h_master_disable_charger(static_sc);
}
static int set_sc_charger_master_hiz_en(bool hiz_en)
{
	return sc89890h_master_set_hiz_en(static_sc, hiz_en);
}
static int set_sc_charger_master_input_curr_lim(int uA)
{
	return sc89890h_set_input_curr_lim(static_sc, uA);
}
static int set_sc_charger_master_input_volt_lim(int uV)
{
	return sc89890h_set_input_volt_lim(static_sc, uV);
}
static int set_sc_charger_master_ichrg_curr(int uA)
{
	return sc89890h_set_ichrg_curr(static_sc, uA);
}
static int set_sc_charger_master_term_curr(int uA)
{
	return sc89890h_set_term_curr(static_sc, uA);
}
static int set_sc_charger_master_prechrg_curr(int uA)
{
	return sc89890h_set_prechrg_curr(static_sc, uA);
}
static int set_sc_charger_master_chrg_voltr(int uV)
{
	int ret = 0;
	if(uV == 4450000){
		ret = sc89890h_set_chrg_volt(static_sc, SC89890H_VREG_V_DEF_uV);
	} else if(uV == 4200000){
		ret = sc89890h_set_chrg_volt(static_sc, SC89890H_VREG_V_HIGH_TEMP);
	}else {
		M_SC_LOGE("invalid num; select:4.45v or 4.2v; \n");
	}
	return ret;
}
/****************************************************************/
/**********************get chg functions ************************/
/****************************************************************/
static int get_sc_charger_master_detect_is_done(void)
{
	return sc89890h_master_dpdm_detect_is_done(static_sc);
}
static int get_sc_charger_master_input_curr_lim(void)
{
	return sc89890h_get_input_curr_lim(static_sc);
}
static int get_sc_charger_master_ichrg_curr(void)
{
	return sc89890h_get_ichg_curr(static_sc);
}
static int get_sc_charger_master_input_volt_lim(void)
{
	return sc89890h_get_input_volt_lim(static_sc);
}
static int get_sc_charger_master_charger_output_power(void)
{
	return sc89890h_master_get_charger_output_power(static_sc);
}
static int get_sc_charger_master_sc89890h_get_state(void)
{
	return sc89890h_master_get_state(static_sc, &static_sc->state);
}
int get_sc_charger_master_term_curr(void)
{
	return sc89890h_get_term_curr(static_sc);
}
int get_sc_charger_master_prechrg_curr(void)
{
	return sc89890h_get_prechrg_curr(static_sc);
}
int get_sc_charger_master_chrg_volt(void)
{
	return sc89890h_get_chrg_volt(static_sc);
}
static int get_sc_is_charging_done(void)
{
	if(sc89890h_get_is_charging_done(static_sc) == 3)
		return 1;
	else
		return 0;
}

static void get_sc_chg_ic_register(void)
{
	sc89890h_master_dump_register(static_sc);
}

/****************************************************************/
/************************psy functions **************************/
/****************************************************************/
//sc_get_power_status
static int get_sc_charger_status(void)
{

	if (!static_sc->state.chrg_type || (static_sc->state.chrg_type == SC89890H_OTG_MODE) || static_sc->state.hiz_en)
		return POWER_SUPPLY_STATUS_DISCHARGING;

	else if (!static_sc->state.chrg_stat)
		return POWER_SUPPLY_STATUS_NOT_CHARGING;
	else if (static_sc->state.chrg_stat == SC89890H_TERM_CHRG)
		return POWER_SUPPLY_STATUS_FULL;
	else
		return POWER_SUPPLY_STATUS_CHARGING;
}

static int get_sc_charger_health(void)
{
	int value = 0;
	if (static_sc->state.chrg_fault & 0xF8)
		value = POWER_SUPPLY_HEALTH_OVERVOLTAGE;
	else
		value = POWER_SUPPLY_HEALTH_GOOD;
	
	switch (static_sc->state.health) {
	case SC89890H_TEMP_HOT:
		value = POWER_SUPPLY_HEALTH_HOT;
		break;
	case SC89890H_TEMP_WARM:
		value = POWER_SUPPLY_HEALTH_WARM;
		break;
	case SC89890H_TEMP_COOL:
		value = POWER_SUPPLY_HEALTH_COOL;
		break;
	case SC89890H_TEMP_COLD:
		value = POWER_SUPPLY_HEALTH_COLD;
		break;
	}
	return value;
}

static int get_sc_charger_online(bool realtime)
{
	int rc = 0, chrg_stat;
	if(realtime){
		rc = regmap_read(static_sc->regmap, SC89890H_CHRG_STAT1, &chrg_stat);
		if (rc){
			rc = regmap_read(static_sc->regmap, SC89890H_CHRG_STAT1, &chrg_stat);
			if (rc){
				M_SC_LOGE("%s read SC89890H_CHRG_STAT1 fail\n",__func__);
				return rc;
			}
		}
		rc = !!(chrg_stat & SC89890H_CHRG_PG_STAT);
	}else{
		rc = static_sc->state.online;
	}
	return rc;
}
static int get_sc_charger_vbus_gd(bool realtime)
{
	int rc = 0, chrg_param_2;
	if(realtime){
		rc = regmap_read(static_sc->regmap, SC89890H_CHRG_STAT6, &chrg_param_2);
		if (rc){
			M_SC_LOGE("read SC89890H_CHRG_STAT6 fail\n");
			return rc;
		}
		rc = !!(chrg_param_2 & SC89890H_VBUS_GOOD);
	} else {
		rc = static_sc->state.vbus_gd;
	}
	return rc;
}

static int get_sc_charger_usb_type(void)
{
	return get_charger_type(static_sc);
}
static int get_sc_charger_charger_type(void)
{
	int value = 0;
	switch (static_sc->state.chrg_stat) {
	case SC89890H_PRECHRG:
		value = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
		break;
	case SC89890H_FAST_CHRG:
		value = POWER_SUPPLY_CHARGE_TYPE_FAST;
		break;
	case SC89890H_TERM_CHRG:
		value = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
		break;
	case SC89890H_NOT_CHRGING:
		value = POWER_SUPPLY_CHARGE_TYPE_NONE;
		break;
	default:
		value = POWER_SUPPLY_CHARGE_TYPE_UNKNOWN;
		break;
	}
	return value;
}
static int get_sc_charger_type(void)
{
	enum power_supply_type type;
	switch(static_sc->state.chrg_type) {
		case SC89890H_USB_SDP:
			type = POWER_SUPPLY_TYPE_USB;
			break;

		case SC89890H_USB_CDP:
			type = POWER_SUPPLY_TYPE_USB_CDP;
			break;

		case SC89890H_USB_DCP:
			type = POWER_SUPPLY_TYPE_USB_DCP;
			break;

		case SC89890H_USB_HVDCP:
			type = POWER_SUPPLY_TYPE_USB_HVDCP;
			break;

		case SC89890H_NON_STANDARD:
			type = POWER_SUPPLY_TYPE_USB_FLOAT;
			break;

		default:
			type = POWER_SUPPLY_TYPE_UNKNOWN;
			break;
	}

	// M_SC_LOGE("psy.type = %d\n",type);
	return type;
}
static int get_sc_charger_charging_enabled(void)
{
	int value = 0;
	if(!static_sc->state.chrg_en)
		value = 1;
	if(static_sc->state.hiz_en)
		value = 2;
	return value;
}
/****************************************************************/
/************************qc functions **************************/
/****************************************************************/
static int qc_sc_charger_enable_qc20_hvdcp_9v(void)
{
	return sc89890h_enable_qc20_hvdcp_9v(static_sc);
}
static int qc_sc_charger_enable_qc20_hvdcp_12v(void)
{
	return sc89890h_enable_qc20_hvdcp_12v(static_sc);
}
static int qc_sc_charger_enable_qc30_hvdcp(void)
{
	return sc89890h_enable_qc30_hvdcp(static_sc);
}
static int qc_sc_charger_qc30_step_up_vbus(void)
{
	return sc89890h_qc30_step_up_vbus(static_sc);
}
static int qc_sc_charger_qc30_step_down_vbus(void)
{
	return sc89890h_qc30_step_down_vbus(static_sc);
}
static struct charging_info_ops sc_charger_info_driver = {
	.charging_info_name = "sc89890h_master",
	//psy chg
	.charging_info_get_health = get_sc_charger_health,
	.charging_info_get_online = get_sc_charger_online,
	.charging_info_get_vbus_gd = get_sc_charger_vbus_gd,
	.charging_info_get_usb_type = get_sc_charger_usb_type,
	.charging_info_get_type= get_sc_charger_type,
	.charging_info_get_charging_enabled = get_sc_charger_charging_enabled,
	.charging_info_get_charger_type = get_sc_charger_charger_type,
	.charging_info_get_status = get_sc_charger_status,
	//set chg
	.charging_info_set_rerun_apsd = set_sc_charger_master_rerun_apsd,
	.charging_info_set_enable_charger = set_sc_charger_master_enable_charger,
	.charging_info_set_disable_charger = set_sc_charger_master_disable_charger,
	.charging_info_set_hiz_en = set_sc_charger_master_hiz_en,
	.charging_info_set_input_curr_lim = set_sc_charger_master_input_curr_lim,
	.charging_info_set_input_volt_lim = set_sc_charger_master_input_volt_lim,
	.charging_info_set_ichrg_curr = set_sc_charger_master_ichrg_curr,
	.charging_info_set_term_curr = set_sc_charger_master_term_curr,
	.charging_info_set_prechrg_curr = set_sc_charger_master_prechrg_curr,
	.charging_info_set_chrg_volt = set_sc_charger_master_chrg_voltr,
	.charging_info_set_hvdcp_en = set_sc_charger_master_chrg_hvdcp_en,
	//get chg
	.charging_info_get_detect_is_done = get_sc_charger_master_detect_is_done,
	.charging_info_get_input_curr_lim = get_sc_charger_master_input_curr_lim,
	.charging_info_get_ichrg_curr = get_sc_charger_master_ichrg_curr,
	.charging_info_get_input_volt_lim = get_sc_charger_master_input_volt_lim,
	.charging_info_get_charger_output_power = get_sc_charger_master_charger_output_power,
	.charging_info_get_state = get_sc_charger_master_sc89890h_get_state,
	.charging_info_get_term_curr = get_sc_charger_master_term_curr,
	.charging_info_get_prechrg_curr = get_sc_charger_master_prechrg_curr,
	.charging_info_get_chrg_volt = get_sc_charger_master_chrg_volt,
	.charging_info_get_is_charging_done = get_sc_is_charging_done,
	.charging_info_get_chg_ic_register = get_sc_chg_ic_register,
	//qc chg
	.charging_info_enable_qc20_hvdcp_9v = qc_sc_charger_enable_qc20_hvdcp_9v,
	.charging_info_enable_qc20_hvdcp_12v = qc_sc_charger_enable_qc20_hvdcp_12v,
	.charging_info_enable_qc30_hvdcp = qc_sc_charger_enable_qc30_hvdcp,
	.charging_info_set_qc30_step_up_vbus = qc_sc_charger_qc30_step_up_vbus,
	.charging_info_set_qc30_step_down_vbus = qc_sc_charger_qc30_step_down_vbus,
};


static void sc89890h_master_dump_register(struct sc89890h_device * sc)
{
	int i = 0;
	int reg[SC89890H_CHRG_PN + 1] = {0,};

	for(i=0; i<=SC89890H_CHRG_PN; i++) {
		regmap_read(sc->regmap, i, &reg[i]);
		mdelay(1);
	}
	M_SC_LOGD("[0]%X [1]%X [2]%X [3]%X [4]%X [5]%X [6]%X [7]%X \
	[8]%X [9]%X [a]%X [b]%X [c]%X [d]%X [e]%X [f]%X [10]%X [11]%X [12]%X [13]%X [14]%X\n",
		reg[SC89890H_CHRG_INPUT_CONTROL], reg[SC89890H_CHRG_DPDM_CONTROL1],
		reg[SC89890H_CHRG_DPDM_CONTROL2], reg[SC89890H_CHRG_SYSTEM_CONTROL1],
		reg[SC89890H_CHRG_ICC], reg[SC89890H_CHRG_ITC_ITERM],
		reg[SC89890H_CHRG_VBAT_REG], reg[SC89890H_CHRG_SYSTEM_CONTROL2],
		reg[SC89890H_CHRG_TREG], reg[SC89890H_CHRG_SYSTEM_CONTROL3],
		reg[SC89890H_CHRG_BOOST_CONTROL], reg[SC89890H_CHRG_STAT1],
		reg[SC89890H_CHRG_STAT2], reg[SC89890H_CHRG_VIMDPM],
		reg[SC89890H_CHRG_STAT3], reg[SC89890H_CHRG_STAT4],
		reg[SC89890H_CHRG_STAT5], reg[SC89890H_CHRG_STAT6],
		reg[SC89890H_CHRG_STAT7], reg[SC89890H_CHRG_STAT8],
		reg[SC89890H_CHRG_PN]);
}

static bool sc89890h_master_dpdm_detect_is_done(struct sc89890h_device * sc)
{
	int chrg_stat;
	int ret;

    sc89890h_test(sc);

	ret = regmap_read(sc->regmap, SC89890H_CHRG_DPDM3, &chrg_stat);
	if(ret) {
		dev_err(sc->dev, "Check DPDM detecte error\n");
        return false;
	}

	dev_err(sc->dev, "--------->0x%02x\r\n", chrg_stat);

    sc89890h_test(sc);

	return (chrg_stat & SC89890H_INPUT_DET_DONE) ? true : false;
}

#ifdef SC89890H_MASTER_ENABLE_IRQ
static void charger_master_monitor_work_func(struct work_struct *work)
{
	int ret = 0;
	struct sc89890h_device * sc = NULL;
	struct delayed_work *charge_monitor_work = NULL;
	struct sc89890h_state state;
	int check_timer = 3;
//	int vinlim;

	charge_monitor_work = container_of(work, struct delayed_work, work);
	if(charge_monitor_work == NULL) {
		M_SC_LOGE("Cann't get charge_monitor_work\n");
		return;
	}
	sc = container_of(charge_monitor_work, struct sc89890h_device, charge_monitor_work);
	if(sc == NULL) {
		M_SC_LOGE("Cann't get sc \n");
		return;
	}

	ret = sc89890h_master_get_state(sc, &state);
	// FIXME rerun adsp
	while ( (state.chrg_type != SC89890H_USB_HVDCP && state.chrg_type !=
		SC89890H_USB_SDP && state.chrg_type != SC89890H_USB_CDP) && check_timer>0 ) {
		check_timer--;
		// regualator_ops_for_charger(true);
		// vinlim = sc89890h_get_input_volt_lim(sc);
		// sc89890h_set_input_volt_lim(sc, HVDCP_VINDPM_VOL);
		// sc89890h_set_ichrg_curr(sc, 500000);
		// sc89890h_rerun_apsd(sc);
		// msleep(3000);
		// ret = sc89890h_master_get_state(sc, &state);
		// if( state.chrg_type != SC89890H_USB_HVDCP )
		// 	sc89890h_set_input_volt_lim(sc, vinlim);
		// else
		// 	break;
		// M_SC_LOGE("sc89890h_rerun_apsd check_timer: %d, state.chrg_type:%x!, vinlim:%d \n",
		// 	check_timer, state.chrg_type, vinlim);
	}
	mutex_lock(&sc->lock);
	sc->state = state;
	mutex_unlock(&sc->lock);

	if (!sc->state.vbus_gd) {
		M_SC_LOGE("not present vbus_status \n");
		goto OUT;
	}

	// sc89890h_master_dump_register(sc);

	power_supply_changed(sc->charger);
	power_supply_changed(sc->usb);

OUT:
	schedule_delayed_work(&sc->charge_monitor_work, 10*HZ);
}
#endif

#ifdef SC89890H_MASTER_ENABLE_IRQ
static void charger_master_detect_work_func(struct work_struct *work)
{
	struct delayed_work *charge_detect_delayed_work = NULL;
	struct sc89890h_device * sc = NULL;
	// int curr_in_limit = 0;
	struct sc89890h_state state;
	int ret;

	charge_detect_delayed_work = container_of(work, struct delayed_work, work);
	if(charge_detect_delayed_work == NULL) {
		M_SC_LOGE("Cann't get charge_detect_delayed_work\n");
		goto err;
	}
	sc = container_of(charge_detect_delayed_work, struct sc89890h_device, charge_detect_delayed_work);
	if(sc == NULL) {
		M_SC_LOGE("Cann't get sc89890h_device\n");
		goto err;
	}

	if (!sc->charger_wakelock->active)
		__pm_stay_awake(sc->charger_wakelock);


	M_SC_LOGE("irq entry dump register!\n");
	sc89890h_master_dump_register(sc);


	ret = sc89890h_master_get_state(sc, &state);
	mutex_lock(&sc->lock);
	sc->state = state;	
	mutex_unlock(&sc->lock);	
	
	if(!sc->state.vbus_gd) {
		dev_err(sc->dev, "Vbus not present, disable charge\n");
		sc89890h_master_disable_charger(sc);
		goto err;
	}
	if(!state.online)
	{
		dev_err(sc->dev, "Vbus not online\n");		
		goto err;
	}

	if(!sc89890h_master_dpdm_detect_is_done(sc)) {
		dev_err(sc->dev, "DPDM detecte not done, disable charge\n");
		goto err;
	}

	switch(sc->state.chrg_type) {
		case SC89890H_USB_SDP:
			M_SC_LOGE("SC89890H master charger type: SDP\n");
			// curr_in_limit = 500000;
			break;
		case SC89890H_USB_CDP:
			M_SC_LOGE("SC89890H master charger type: CDP\n");
			// curr_in_limit = 1500000;
			break;
		case SC89890H_USB_DCP:
			M_SC_LOGE("SC89890H master charger type: DCP\n");
			// curr_in_limit = 2400000;
			break;
		case SC89890H_USB_HVDCP:
			M_SC_LOGE("SC89890H master charger type: HVDCP\n");
			regmap_write(sc->regmap, SC89890H_CHRG_DPDM_CONTROL1, 0xC9);
			//curr_in_limit = 1230000;
			break;
		case SC89890H_UNKNOWN:
			M_SC_LOGE("SC89890H master charger type: UNKNOWN\n");
			// curr_in_limit = 500000;
			break;
		case SC89890H_NON_STANDARD:
			M_SC_LOGE("SC89890H master charger type: NON_STANDARD\n");
			// curr_in_limit = 1000000;
			break;
		case SC89890H_OTG_MODE:
			M_SC_LOGE("SC89890H master OTG mode do nothing\n");
			goto err;
		default:
			M_SC_LOGE("SC89890H master charger type: default\n");
			// curr_in_limit = 500000;
			//break;
			return;
	}
	//FIXME qc
	// if(sc->state.chrg_type != SC89890H_USB_HVDCP) {
	// 	sc89890h_set_input_volt_lim(sc, vinlim);
	// }
	//set charge parameters
	// dev_err(sc->dev, "Update: curr_in_limit = %d\n", curr_in_limit);
	// sc89890h_set_input_curr_lim(sc, curr_in_limit);
	// sc89890h_set_input_volt_lim(sc, 4500000);

	//enable charge


	sc89890h_master_enable_charger(sc);


	// sc89890h_master_dump_register(sc);
	power_supply_changed(sc->charger);
	power_supply_changed(sc->usb);
//	power_supply_changed(sc->ac);

	mmi_charger_do_schedule_charging_work();

	return;
err:
	//release wakelock

	// mmi_charger_update_charging_status();

	power_supply_changed(sc->charger);
	power_supply_changed(sc->usb);
//	power_supply_changed(sc->ac);	
	dev_err(sc->dev, "Relax wakelock\n");
	__pm_relax(sc->charger_wakelock);
	return;
}

static irqreturn_t sc89890h_master_irq_handler_thread(int irq, void *private)
{
	struct sc89890h_device *sc = private;

	//lock wakelock

	schedule_delayed_work(&sc->charge_detect_delayed_work, 0);


	//power_supply_changed(sc->charger);
	return IRQ_HANDLED;
}
#endif

static enum power_supply_property sc89890h_power_supply_props[] = {
	POWER_SUPPLY_PROP_MANUFACTURER,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
	POWER_SUPPLY_PROP_CHARGE_TYPE,
	POWER_SUPPLY_PROP_USB_TYPE,
	POWER_SUPPLY_PROP_PRESENT
};

static char *sc89890h_charger_supplied_to[] = {
	"battery",
};

static struct power_supply_desc sc89890h_power_supply_desc = {
	.name = "primary-charger",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.usb_types = sc89890h_master_usb_type,
	.num_usb_types = ARRAY_SIZE(sc89890h_master_usb_type),
	.properties = sc89890h_power_supply_props,
	.num_properties = ARRAY_SIZE(sc89890h_power_supply_props),
	.get_property = sc89890h_master_charger_get_property,
	.set_property = sc89890h_master_charger_set_property,
	.property_is_writeable = sc89890h_master_property_is_writeable,
};


static bool sc89890h_is_volatile_reg(struct device *dev, unsigned int reg)
{
	switch (reg) {
		case SC89890H_CHRG_INPUT_CONTROL...SC89890H_CHRG_DPDM3:
			return true;
		default:
			return false;
	}
}

static const struct regmap_config sc89890h_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,

    .max_register = SC89890H_CHRG_DPDM3,
	.reg_defaults	= sc89890h_reg_defs,
	.num_reg_defaults = ARRAY_SIZE(sc89890h_reg_defs),
	.cache_type = REGCACHE_RBTREE,
	
	.volatile_reg = sc89890h_is_volatile_reg,
};

static int sc89890h_power_supply_init(struct sc89890h_device *sc,
							struct device *dev)
{
	struct power_supply_config psy_cfg = { .drv_data = &sc_charger_info_driver,
						.of_node = dev->of_node, };

	psy_cfg.supplied_to = sc89890h_charger_supplied_to;
	psy_cfg.num_supplicants = ARRAY_SIZE(sc89890h_charger_supplied_to);

	sc->charger = devm_power_supply_register(sc->dev,
						 &sc89890h_power_supply_desc,
						 &psy_cfg);
	if (IS_ERR(sc->charger))
		return -EINVAL;
	
	return 0;
}

/************************
 * USB PSY REGISTRATION *
 ************************/
static enum power_supply_property sc89890h_usb_props[] = {
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_CURRENT_MAX,
	POWER_SUPPLY_PROP_TYPE,
	POWER_SUPPLY_PROP_TX_ADAPTER,
	POWER_SUPPLY_PROP_VOLTAGE_MAX,
//	POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN,
//	POWER_SUPPLY_PROP_SCOPE,
//	POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
//	POWER_SUPPLY_PROP_POWER_NOW,
};

static int sc89890h_usb_get_prop(struct power_supply *psy,
		enum power_supply_property psp,
		union power_supply_propval *val)
{
	struct sc89890h_device *sc = static_sc;
//	struct smb_charger *chg = &chip->chg;
	int ret = 0;
	struct sc89890h_state state;
	mutex_lock(&sc->lock);
	state = sc->state;
	mutex_unlock(&sc->lock);

	val->intval = 0;

	switch (psp) {
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = state.vbus_gd;
		break;
	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = state.online;
		break;
//	case POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN:
//		rc = smblib_get_prop_usb_voltage_max_design(chg, val);
//		break;
	case POWER_SUPPLY_PROP_VOLTAGE_MAX:
		ret = sc89890h_get_input_volt_lim(sc);
		if (ret < 0)
			return ret;

		val->intval = ret;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
//		rc = smblib_get_prop_usb_voltage_now(chg, val);
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
//		rc = smblib_get_prop_usb_current_now(chg, val);
		break;
	case POWER_SUPPLY_PROP_CURRENT_MAX:
		ret = sc89890h_get_input_curr_lim(sc);
		if (ret < 0)
			return ret;

		val->intval = ret;
		break;
	case POWER_SUPPLY_PROP_TYPE:
		val->intval = get_charger_type(sc);
		break;
	case POWER_SUPPLY_PROP_TX_ADAPTER:
		M_SC_LOGE("sc89890h_usb_get_prop charge type :%d\n", sc->state.chrg_type);
		switch(sc->state.chrg_type) {
			case SC89890H_USB_SDP:
				sc89890h_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB;
				val->intval = POWER_SUPPLY_TYPE_USB;
				M_SC_LOGE("sc89890h_usb_get_prop sc89890h_usb_psy_desc.type :%d\n", sc89890h_usb_psy_desc.type);
				break;

			case SC89890H_USB_CDP:
				sc89890h_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB_CDP;
				val->intval = POWER_SUPPLY_TYPE_USB_CDP;
				M_SC_LOGE("sc89890h_usb_get_prop sc89890h_usb_psy_desc.type :%d\n", sc89890h_usb_psy_desc.type);
				break;

			case SC89890H_USB_DCP:
				sc89890h_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB_DCP;
				val->intval = POWER_SUPPLY_TYPE_USB_DCP;
				M_SC_LOGE("sc89890h_usb_get_prop sc89890h_usb_psy_desc.type :%d\n", sc89890h_usb_psy_desc.type);
				break;

			case SC89890H_USB_HVDCP:
				sc89890h_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB_HVDCP;
				val->intval = POWER_SUPPLY_TYPE_USB_HVDCP;
				M_SC_LOGE("sc89890h_usb_get_prop sc89890h_usb_psy_desc.type :%d\n", sc89890h_usb_psy_desc.type);
				break;


			case SC89890H_NON_STANDARD:
				sc89890h_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB;
				val->intval = POWER_SUPPLY_TYPE_USB_FLOAT;

				break;
			default:
				sc89890h_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB;
				val->intval = POWER_SUPPLY_TYPE_UNKNOWN;
				M_SC_LOGE("sc89890h_usb_get_prop sc89890h_usb_psy_desc.type :%d\n", sc89890h_usb_psy_desc.type);
				break;
		}

		if(!state.vbus_gd) {
			sc89890h_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB_PD;
		}

		M_SC_LOGE("sc89890h_usb_get_prop sc89890h_usb_psy_desc.type :%d\n", sc89890h_usb_psy_desc.type);
		break;
	default:
		ret = -EINVAL;
		break;
	}

	if (ret < 0) {
		return -ENODATA;
	}

	return 0;
}

static int sc89890h_usb_set_prop(struct power_supply *psy,
		enum power_supply_property psp,
		const union power_supply_propval *val)
{
//	struct sc89890h_device *sc = static_sc;
	int rc = 0;

	switch (psp) {
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
//		rc = smblib_set_prop_sdp_current_max(chg, val->intval);
		break;
	case POWER_SUPPLY_PROP_POWER_NOW:
//			chg->qc3p5_detected_mw = val->intval;
		break;
	default:
		M_SC_LOGE("Set prop %d is not supported in usb psy\n",
				psp);
		rc = -EINVAL;
		break;
	}

	return rc;
}

static int sc89890h_usb_prop_is_writeable(struct power_supply *psy,
		enum power_supply_property psp)
{
	switch (psp) {
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
	case POWER_SUPPLY_PROP_POWER_NOW:
		return 1;
	default:
		break;
	}

	return 0;
}

static struct power_supply_desc sc89890h_usb_psy_desc = {
	.name = "master-usb",
	.type = POWER_SUPPLY_TYPE_USB_PD,
	.properties = sc89890h_usb_props,
	.num_properties = ARRAY_SIZE(sc89890h_usb_props),
	.get_property = sc89890h_usb_get_prop,
	.set_property = sc89890h_usb_set_prop,
	.property_is_writeable = sc89890h_usb_prop_is_writeable,
};

static int sc89890h_init_usb_psy(struct sc89890h_device *sc,
							struct device *dev)
{
	struct power_supply_config usb_cfg = {};

	usb_cfg.drv_data = sc;
	usb_cfg.of_node = dev->of_node;
	
	usb_cfg.supplied_to = sc89890h_charger_supplied_to;
	usb_cfg.num_supplicants = ARRAY_SIZE(sc89890h_charger_supplied_to);
	
	sc->usb = devm_power_supply_register(sc->dev,
						  &sc89890h_usb_psy_desc,
						  &usb_cfg);
	if (IS_ERR(sc->usb)) {
		M_SC_LOGE("Couldn't register USB power supply\n");
		return PTR_ERR(sc->usb);
	}

	return 0;
}

static int sc89890h_hw_init(struct sc89890h_device *sc)
{
	int ret = 0;	
	struct power_supply_battery_info bat_info = { };	

	regmap_update_bits(sc->regmap, SC89890H_CHRG_PN, 
            SC89890H_REG_RST_MASK, SC89890H_REG_RST_RESET);
	sc89890h_set_wdt_rst(sc,1);
	sc89890h_set_watchdog_timer(sc,0);  //disable WTDOS

	//disable IINDPM_INT start
	sc89890h_test(sc);
	regmap_update_bits(sc->regmap, SC89890H_CHRG_DPDM3,
			SC89890H_IINDPM_INT_MASK,SC89890H_IINDPM_INT_MASK);
	sc89890h_test(sc);
	//disable IINDPM_INT end
	sc89890h_set_vsys_min(sc, 3500);//set vSysMin
	sc89890h_ilim_enable(sc,false);


	bat_info.constant_charge_current_max_ua =
			SC89890H_ICHRG_I_DEF_uA;

	bat_info.constant_charge_voltage_max_uv =
			SC89890H_VREG_V_DEF_uV;

	bat_info.precharge_current_ua =
			SC89890H_PRECHRG_I_DEF_uA;

	bat_info.charge_term_current_ua =
			SC89890H_TERMCHRG_I_DEF_uA;

	sc->init_data.max_ichg =
			SC89890H_ICHRG_I_MAX_uA;

	sc->init_data.max_vreg =
			SC89890H_VREG_V_MAX_uV;

	ret = sc89890h_set_ichrg_curr(sc,
				bat_info.constant_charge_current_max_ua);
	if (ret)
		goto err_out;

	ret = sc89890h_set_prechrg_curr(sc, bat_info.precharge_current_ua);
	if (ret)
		goto err_out;

	ret = sc89890h_set_chrg_volt(sc,
				bat_info.constant_charge_voltage_max_uv);
	if (ret)
		goto err_out;

	ret = sc89890h_set_term_curr(sc, bat_info.charge_term_current_ua);
	if (ret)
		goto err_out;

	ret = sc89890h_set_input_curr_lim(sc, sc->init_data.ilim);
	if (ret)
		goto err_out;

	ret = sc89890h_set_vac_ovp(sc);//14V
	if (ret)
		goto err_out;


	ret = sc89890h_set_recharge_volt(sc, 200);//100~200mv


	if (ret)
		goto err_out;


	ret = sc89890h_hvdcp_en(sc, false);
	if(ret)
		goto err_out;


	dev_notice(sc->dev, "ichrg_curr:%d prechrg_curr:%d chrg_vol:%d"
		" term_curr:%d input_curr_lim:%d",
		bat_info.constant_charge_current_max_ua,
		bat_info.precharge_current_ua,
		bat_info.constant_charge_voltage_max_uv,
		bat_info.charge_term_current_ua,
		sc->init_data.ilim);

	return 0;

err_out:
	return ret;
}

static int sc89890h_parse_dt(struct sc89890h_device *sc)
{
    int ret;
    u32 val = 0;
#ifdef SC89890H_MASTER_ENABLE_IRQ
    int irq_gpio = 0, irqn = 0;
#endif

    ret = device_property_read_u32(sc->dev,
                        "input-voltage-limit-microvolt",
                        &sc->init_data.vlim);
    if (ret)
        sc->init_data.vlim = SC89890H_VINDPM_DEF_uV;

    if (sc->init_data.vlim > SC89890H_VINDPM_V_MAX_uV ||
        sc->init_data.vlim < SC89890H_VINDPM_V_MIN_uV)
        return -EINVAL;

    ret = device_property_read_u32(sc->dev,
                        "input-current-limit-microamp",
                        &sc->init_data.ilim);
    if (ret)
        sc->init_data.ilim = SC89890H_IINDPM_DEF_uA;

    if (sc->init_data.ilim > SC89890H_IINDPM_I_MAX_uA ||
        sc->init_data.ilim < SC89890H_IINDPM_I_MIN_uA)
        return -EINVAL;

#ifdef SC89890H_MASTER_ENABLE_IRQ
    irq_gpio = of_get_named_gpio(sc->dev->of_node, "sc,irq-gpio", 0);
    if (!gpio_is_valid(irq_gpio))
    {
        dev_err(sc->dev, "%s: %d gpio get failed\n", __func__, irq_gpio);
        return -EINVAL;
    }
    ret = gpio_request(irq_gpio, "sc89890h irq pin");
    if (ret) {
        dev_err(sc->dev, "%s: %d gpio request failed\n", __func__, irq_gpio);
        return ret;
    }
    gpio_direction_input(irq_gpio);
    irqn = gpio_to_irq(irq_gpio);
    if (irqn < 0) {
        dev_err(sc->dev, "%s:%d gpio_to_irq failed\n", __func__, irqn);
        return irqn;
    }
    sc->client->irq = irqn;
#endif
    /* sw jeita */
    sc->enable_sw_jeita = of_property_read_bool(sc->dev->of_node, "enable_sw_jeita");

    if (of_property_read_u32(sc->dev->of_node, "jeita_temp_above_t4_cv", &val) >= 0)
        sc->data.jeita_temp_above_t4_cv = val;
    else {
        dev_err(sc->dev, "use default JEITA_TEMP_ABOVE_T4_CV:%d\n",JEITA_TEMP_ABOVE_T4_CV);
        sc->data.jeita_temp_above_t4_cv = JEITA_TEMP_ABOVE_T4_CV;
    }

    if (of_property_read_u32(sc->dev->of_node, "jeita_temp_t3_to_t4_cv", &val) >= 0)
        sc->data.jeita_temp_t3_to_t4_cv = val;
    else {
        dev_err(sc->dev, "use default JEITA_TEMP_T3_TO_T4_CV:%d\n",JEITA_TEMP_T3_TO_T4_CV);
        sc->data.jeita_temp_t3_to_t4_cv = JEITA_TEMP_T3_TO_T4_CV;
    }

    if (of_property_read_u32(sc->dev->of_node, "jeita_temp_t2_to_t3_cv", &val) >= 0)
        sc->data.jeita_temp_t2_to_t3_cv = val;
    else {
        dev_err(sc->dev, "use default JEITA_TEMP_T2_TO_T3_CV:%d\n",JEITA_TEMP_T2_TO_T3_CV);
        sc->data.jeita_temp_t2_to_t3_cv = JEITA_TEMP_T2_TO_T3_CV;
    }

    if (of_property_read_u32(sc->dev->of_node, "jeita_temp_t1_to_t2_cv", &val) >= 0)
        sc->data.jeita_temp_t1_to_t2_cv = val;
    else {
        dev_err(sc->dev, "use default JEITA_TEMP_T1_TO_T2_CV:%d\n",JEITA_TEMP_T1_TO_T2_CV);
        sc->data.jeita_temp_t1_to_t2_cv = JEITA_TEMP_T1_TO_T2_CV;
    }

    if (of_property_read_u32(sc->dev->of_node, "jeita_temp_t0_to_t1_cv", &val) >= 0)
        sc->data.jeita_temp_t0_to_t1_cv = val;
    else {
        dev_err(sc->dev, "use default JEITA_TEMP_T0_TO_T1_CV:%d\n",JEITA_TEMP_T0_TO_T1_CV);
        sc->data.jeita_temp_t0_to_t1_cv = JEITA_TEMP_T0_TO_T1_CV;
    }

    if (of_property_read_u32(sc->dev->of_node, "jeita_temp_below_t0_cv", &val) >= 0)
        sc->data.jeita_temp_below_t0_cv = val;
    else {
        dev_err(sc->dev, "use default JEITA_TEMP_BELOW_T0_CV:%d\n",JEITA_TEMP_BELOW_T0_CV);
        sc->data.jeita_temp_below_t0_cv = JEITA_TEMP_BELOW_T0_CV;
    }
    M_SC_LOGE("enable_sw_jeita = %d,CV1 = %d,CV2 = %d,CV3 = %d,CV4 = %d,CV5 = %d,CV6 = %d\n",
            sc->enable_sw_jeita,sc->data.jeita_temp_above_t4_cv,sc->data.jeita_temp_t3_to_t4_cv,
            sc->data.jeita_temp_t2_to_t3_cv,sc->data.jeita_temp_t1_to_t2_cv,
            sc->data.jeita_temp_t0_to_t1_cv,sc->data.jeita_temp_below_t0_cv);

    if (of_property_read_u32(sc->dev->of_node, "jeita_temp_above_t4_cc_current", &val) >= 0)
        sc->data.jeita_temp_above_t4_cc_current = val;

    if (of_property_read_u32(sc->dev->of_node, "jeita_temp_t3_to_t4_cc_current", &val) >= 0)
        sc->data.jeita_temp_t3_to_t4_cc_current = val;
    else
        sc->data.jeita_temp_t3_to_t4_cc_current = JEITA_TEMP_T3_TO_T4_CC_CURRENT;

    if (of_property_read_u32(sc->dev->of_node, "jeita_temp_t2_to_t3_cc_current", &val) >= 0)
        sc->data.jeita_temp_t2_to_t3_cc_current = val;
    else
        sc->data.jeita_temp_t2_to_t3_cc_current = JEITA_TEMP_T2_TO_T3_CC_CURRENT;

    if (of_property_read_u32(sc->dev->of_node, "jeita_temp_t1_to_t2_cc_current", &val) >= 0)
        sc->data.jeita_temp_t1_to_t2_cc_current = val;
    else
        sc->data.jeita_temp_t1_to_t2_cc_current = JEITA_TEMP_T1_TO_T2_CC_CURRENT;

    if (of_property_read_u32(sc->dev->of_node, "jeita_temp_below_t0_cc_current", &val) >= 0)
        sc->data.jeita_temp_below_t0_cc_current = val;
    else
        sc->data.jeita_temp_below_t0_cc_current = JEITA_TEMP_BELOW_T0_CC_CURRENT;

    M_SC_LOGE("CC1 = %d,CC2 = %d,CC3 = %d,CC4 = %d,CC5 = %d\n",
            sc->data.jeita_temp_above_t4_cc_current,sc->data.jeita_temp_t3_to_t4_cc_current,
            sc->data.jeita_temp_t2_to_t3_cc_current,sc->data.jeita_temp_t1_to_t2_cc_current,
            sc->data.jeita_temp_below_t0_cc_current);

    if (of_property_read_u32(sc->dev->of_node, "temp_t4_thres", &val) >= 0)
        sc->data.temp_t4_thres = val;
    else {
        dev_err(sc->dev, "use default TEMP_T4_THRES:%d\n",TEMP_T4_THRES);
        sc->data.temp_t4_thres = TEMP_T4_THRES;
    }
    if (of_property_read_u32(sc->dev->of_node, "temp_t4_thres_minus_x_degree", &val) >= 0)
        sc->data.temp_t4_thres_minus_x_degree = val;
    else {
        dev_err(sc->dev,"use default TEMP_T4_THRES_MINUS_X_DEGREE:%d\n",TEMP_T4_THRES_MINUS_X_DEGREE);
        sc->data.temp_t4_thres_minus_x_degree = TEMP_T4_THRES_MINUS_X_DEGREE;
    }

    if (of_property_read_u32(sc->dev->of_node, "temp_t3_thres", &val) >= 0)
        sc->data.temp_t3_thres = val;
    else {
        dev_err(sc->dev,"use default TEMP_T3_THRES:%d\n",TEMP_T3_THRES);
        sc->data.temp_t3_thres = TEMP_T3_THRES;
    }

    if (of_property_read_u32(sc->dev->of_node, "temp_t3_thres_minus_x_degree", &val) >= 0)
        sc->data.temp_t3_thres_minus_x_degree = val;
    else {
        dev_err(sc->dev,"use default TEMP_T3_THRES_MINUS_X_DEGREE:%d\n",TEMP_T3_THRES_MINUS_X_DEGREE);
        sc->data.temp_t3_thres_minus_x_degree = TEMP_T3_THRES_MINUS_X_DEGREE;
    }

    if (of_property_read_u32(sc->dev->of_node, "temp_t2_thres", &val) >= 0)
        sc->data.temp_t2_thres = val;
    else {
        dev_err(sc->dev,"use default TEMP_T2_THRES:%d\n",TEMP_T2_THRES);
        sc->data.temp_t2_thres = TEMP_T2_THRES;
    }

    if (of_property_read_u32(sc->dev->of_node, "temp_t2_thres_plus_x_degree", &val) >= 0)
        sc->data.temp_t2_thres_plus_x_degree = val;
    else {
        dev_err(sc->dev,"use default TEMP_T2_THRES_PLUS_X_DEGREE:%d\n",TEMP_T2_THRES_PLUS_X_DEGREE);
        sc->data.temp_t2_thres_plus_x_degree = TEMP_T2_THRES_PLUS_X_DEGREE;
    }

    if (of_property_read_u32(sc->dev->of_node, "temp_t1_thres", &val) >= 0)
        sc->data.temp_t1_thres = val;
    else {
        dev_err(sc->dev,"use default TEMP_T1_THRES:%d\n",TEMP_T1_THRES);
        sc->data.temp_t1_thres = TEMP_T1_THRES;
    }

    if (of_property_read_u32(sc->dev->of_node, "temp_t1_thres_plus_x_degree", &val) >= 0)
        sc->data.temp_t1_thres_plus_x_degree = val;
    else {
        dev_err(sc->dev,"use default TEMP_T1_THRES_PLUS_X_DEGREE:%d\n",TEMP_T1_THRES_PLUS_X_DEGREE);
        sc->data.temp_t1_thres_plus_x_degree = TEMP_T1_THRES_PLUS_X_DEGREE;
    }

    if (of_property_read_u32(sc->dev->of_node, "temp_t0_thres", &val) >= 0)
        sc->data.temp_t0_thres = val;
    else {
        dev_err(sc->dev,"use default TEMP_T0_THRES:%d\n",TEMP_T0_THRES);
        sc->data.temp_t0_thres = TEMP_T0_THRES;
    }

    if (of_property_read_u32(sc->dev->of_node, "temp_t0_thres_plus_x_degree", &val) >= 0)
        sc->data.temp_t0_thres_plus_x_degree = val;
    else {
        dev_err(sc->dev,"use default TEMP_T0_THRES_PLUS_X_DEGREE:%d\n",TEMP_T0_THRES_PLUS_X_DEGREE);
        sc->data.temp_t0_thres_plus_x_degree = TEMP_T0_THRES_PLUS_X_DEGREE;
    }

    if (of_property_read_u32(sc->dev->of_node, "temp_neg_10_thres", &val) >= 0)
        sc->data.temp_neg_10_thres = val;
    else {
        dev_err(sc->dev,"use default TEMP_NEG_10_THRES:%d\n",TEMP_NEG_10_THRES);
        sc->data.temp_neg_10_thres = TEMP_NEG_10_THRES;
    }
    M_SC_LOGE("thres4 = %d,thres3 = %d,thres2 = %d,thres1 = %d,thres0 = %d\n",
            sc->data.temp_t4_thres,sc->data.temp_t3_thres,
            sc->data.temp_t2_thres,sc->data.temp_t1_thres,
            sc->data.temp_t0_thres);
    return 0;
}

static int sc89890h_set_otg_voltage(struct sc89890h_device *sc, int uv)
{
	int ret = 0;
	int reg_val;
	
    if (uv < SC89890H_CHRG_BOOST_V_BASE) {
        uv = SC89890H_CHRG_BOOST_V_BASE;
    }

    reg_val = (uv - SC89890H_CHRG_BOOST_V_BASE) / SC89890H_CHRG_BOOST_V_LSB;

	reg_val <<= SC89890H_CHRG_BOOST_V_SHIFT;

	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_BOOST_CONTROL,
				  SC89890H_CHRG_BOOST_V_MASK, reg_val);

	return ret;
}

static int sc89890h_set_otg_current(struct sc89890h_device *sc, int ua)
{
	int ret = 0;
    int reg_val;
	
	if (ua <= 500000) {
		reg_val = SC89890H_CHRG_BOOST_I_500;
	} else if (ua <= 750000) {
		reg_val = SC89890H_CHRG_BOOST_I_750;
	} else if (ua <= 1200000) {
		reg_val = SC89890H_CHRG_BOOST_I_1200;
	} else if (ua <= 1400000) {
		reg_val = SC89890H_CHRG_BOOST_I_1400;
	} else if (ua <= 1650000) {
		reg_val = SC89890H_CHRG_BOOST_I_1650;
	} else if (ua <= 1875000) {
		reg_val = SC89890H_CHRG_BOOST_I_1875;
	} else if (ua <= 2150000) {
		reg_val = SC89890H_CHRG_BOOST_I_2150;
	} else {
        reg_val = SC89890H_CHRG_BOOST_I_2450;
    }

    reg_val <<= SC89890H_CHRG_BOOST_I_SHIFT;

	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_BOOST_CONTROL,
        SC89890H_CHRG_BOOST_I_MASK, reg_val);

	return ret;
}

static int sc89890h_master_enable_vbus(struct regulator_dev *rdev)
{
    struct sc89890h_device *sc = rdev_get_drvdata(rdev);
    int ret = 0;

	ret = sc89890h_master_disable_charger(sc);


	otg_status = true;


    ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL1,
            SC89890H_CHRG_OTG_EN_MASK,
            SC89890H_CHRG_OTG_ENABLE << SC89890H_CHRG_OTG_EN_SHIFT);
    //M_SC_LOGE("is enable\n");
    return ret;
}

static int sc89890h_master_disable_vbus(struct regulator_dev *rdev)
{
    struct sc89890h_device *sc = rdev_get_drvdata(rdev);
    int ret = 0;

	ret = sc89890h_master_enable_charger(sc);


	otg_status = false;


    ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL1,
            SC89890H_CHRG_OTG_EN_MASK,
            SC89890H_CHRG_OTG_DISABLE << SC89890H_CHRG_OTG_EN_SHIFT);
    //M_SC_LOGE("is disable\n");
    return ret;
}

static int sc89890h_master_is_enabled_vbus(struct regulator_dev *rdev)
{
    struct sc89890h_device *sc = rdev_get_drvdata(rdev);
    int temp = 0;
    int ret = 0;

    ret = regmap_read(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL1, &temp);

	ret = (temp & SC89890H_CHRG_OTG_EN_MASK)? true : false;
	if(ret != otg_status){
		if(ret){
			ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL1,
					SC89890H_CHRG_OTG_EN_MASK,
					SC89890H_CHRG_OTG_DISABLE << SC89890H_CHRG_OTG_EN_SHIFT);
			return otg_status;
		}else {
			ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL1,
					SC89890H_CHRG_OTG_EN_MASK,
					SC89890H_CHRG_OTG_ENABLE << SC89890H_CHRG_OTG_EN_SHIFT);
			return otg_status;
		}
	}
	return ret;

}

static struct regulator_ops sc89890h_master_vbus_ops = {
	.enable = sc89890h_master_enable_vbus,
	.disable = sc89890h_master_disable_vbus,
	.is_enabled = sc89890h_master_is_enabled_vbus,
};

static struct regulator_desc sc89890h_otg_rdesc = {

	.of_match = "usb-otg-vbus",
	.name = "usb-otg-vbus",

	.ops = &sc89890h_master_vbus_ops,
	.owner = THIS_MODULE,
	.type = REGULATOR_VOLTAGE,
	.fixed_uV = 5000000,
	.n_voltages = 1,
};

static int sc89890h_vbus_regulator_register(struct sc89890h_device *sc)
{
	struct regulator_config config = {};
	int ret = 0;
	/* otg regulator */
	config.dev = sc->dev;
	config.driver_data = sc;
	sc->otg_rdev = devm_regulator_register(sc->dev,
						&sc89890h_otg_rdesc, &config);
	sc->otg_rdev->constraints->valid_ops_mask |= REGULATOR_CHANGE_STATUS;
	if (IS_ERR(sc->otg_rdev)) {
		ret = PTR_ERR(sc->otg_rdev);
		M_SC_LOGE("register otg regulator failed (%d)\n",ret);
	}
	pr_info("%s: sc89890h_otg_rdesc.name = %s \n", __func__, sc89890h_otg_rdesc.name);
	return ret;
}

#if 0
static int sc89890h_master_suspend_notifier(struct notifier_block *nb,
                unsigned long event,
                void *dummy)
{
    struct sc89890h_device *sc = container_of(nb, struct sc89890h_device, pm_nb);

    switch (event) {

    case PM_SUSPEND_PREPARE:
        M_SC_LOGE("sc89890h PM_SUSPEND \n");

        cancel_delayed_work_sync(&sc->charge_monitor_work);

        sc->sc89890h_suspend_flag = 1;

        return NOTIFY_OK;

    case PM_POST_SUSPEND:
        M_SC_LOGE("sc89890h PM_RESUME \n");

        schedule_delayed_work(&sc->charge_monitor_work, 0);

        sc->sc89890h_suspend_flag = 0;

        return NOTIFY_OK;

    default:
        return NOTIFY_DONE;
    }
}
#endif

static int sc89890h_hw_chipid_detect(struct sc89890h_device *sc)
{
    int ret = 0;
    int val = 0;

    ret = regmap_read(sc->regmap, SC89890H_CHRG_PN, &val);
    if (ret < 0)
    {
        M_SC_LOGE("[%s] read SC89890H_CHRG_PN fail\n", __func__);
        return ret;
    }		

    M_SC_LOGE("Reg[0x14]=0x%x\n", val);

	if ((val & SC89890H_PN_MASK) != SC89890H_PN_ID){
        M_SC_LOGE("device not found !!!\n");
        return -1;
    }

    return SC89890H_CHG_IC;
}

static int sc89890h_master_probe(struct i2c_client *client,
			 const struct i2c_device_id *id)
{
    struct device *dev = &client->dev;
    struct sc89890h_device *sc;
    int ret;
    int otg_notify;
    char *name = NULL;

    sc = devm_kzalloc(dev, sizeof(*sc), GFP_KERNEL);
    if (!sc)
        return -ENOMEM;

    sc->client = client;
    sc->dev = dev;

    static_sc = sc;

    mutex_init(&sc->lock);

    strncpy(sc->model_name, id->name, I2C_NAME_SIZE);

    sc->regmap = devm_regmap_init_i2c(client, &sc89890h_regmap_config);
    if (IS_ERR(sc->regmap)) {
        dev_err(dev, "Failed to allocate register map\n");
        return PTR_ERR(sc->regmap);
    }

    i2c_set_clientdata(client, sc);

    ret = sc89890h_hw_chipid_detect(sc);
    if (ret != SC89890H_CHG_IC) {
        return ret;
    }

#ifdef SC89890H_MASTER_ENABLE_IRQ

    INIT_DELAYED_WORK(&sc->charge_detect_delayed_work, charger_master_detect_work_func);
    INIT_DELAYED_WORK(&sc->charge_monitor_work, charger_master_monitor_work_func);

#endif

   // Customer customization
    ret = sc89890h_parse_dt(sc);
    if (ret) {
        dev_err(dev, "Failed to read device tree properties%d\n", ret);
        return ret;
    }

    name = devm_kasprintf(sc->dev, GFP_KERNEL, "%s",
        "sc89890h suspend wakelock");
    sc->charger_wakelock =
        wakeup_source_register(NULL, name);

    /* OTG reporting */
    sc->usb2_phy = devm_usb_get_phy(dev, USB_PHY_TYPE_USB2);
    if (!IS_ERR_OR_NULL(sc->usb2_phy)) {
        INIT_WORK(&sc->usb_work, sc89890h_master_usb_work);
        sc->usb_nb.notifier_call = sc89890h_master_usb_notifier;
        otg_notify = usb_register_notifier(sc->usb2_phy, &sc->usb_nb);
    }

    sc->usb3_phy = devm_usb_get_phy(dev, USB_PHY_TYPE_USB3);
    if (!IS_ERR_OR_NULL(sc->usb3_phy)) {
        INIT_WORK(&sc->usb_work, sc89890h_master_usb_work);
        sc->usb_nb.notifier_call = sc89890h_master_usb_notifier;
        otg_notify = usb_register_notifier(sc->usb3_phy, &sc->usb_nb);
    }

#if 0
    sc->pm_nb.notifier_call = sc89890h_master_suspend_notifier;
    register_pm_notifier(&sc->pm_nb);
#endif

    ret = sc89890h_power_supply_init(sc, dev);
    if (ret) {
        dev_err(dev, "Failed to register power supply\n");
        goto error_out;
    }

    ret = sc89890h_init_usb_psy(sc, dev);
    if (ret) {
        dev_err(dev, "Failed to register usb\n");
        goto error_out;
    }

    ret = sc89890h_hw_init(sc);
    if (ret) {
        dev_err(dev, "Cannot initialize the chip.\n");
        goto error_out;
    }

    //OTG setting

    sc89890h_set_otg_voltage(sc, 5300000); //5.3V
    sc89890h_set_otg_current(sc, 2000000); //2A


    ret = sc89890h_vbus_regulator_register(sc);

#ifdef SC89890H_MASTER_ENABLE_IRQ
    schedule_delayed_work(&sc->charge_monitor_work,100);

    if (client->irq) {
        ret = devm_request_threaded_irq(dev, client->irq, NULL,
                        sc89890h_master_irq_handler_thread,
                        IRQF_TRIGGER_FALLING |
                        IRQF_ONESHOT,
                        dev_name(&client->dev), sc);
        if (ret)
            goto error_out;
        enable_irq_wake(client->irq);
    }
#endif


    M_SC_LOGE("running success...\n");

    return ret;
    error_out:
    if (!IS_ERR_OR_NULL(sc->usb2_phy))
        usb_unregister_notifier(sc->usb2_phy, &sc->usb_nb);

    if (!IS_ERR_OR_NULL(sc->usb3_phy))
        usb_unregister_notifier(sc->usb3_phy, &sc->usb_nb);
    return ret;
}

static int sc89890h_master_charger_remove(struct i2c_client *client)
{
    struct sc89890h_device *sc = i2c_get_clientdata(client);
    if(IS_ERR(sc->usb2_phy)){
		goto err;
    }

#ifdef SC89890H_MASTER_ENABLE_IRQ
	if(sc->charge_monitor_work.work.func)
    	cancel_delayed_work_sync(&sc->charge_monitor_work);
#endif

    if(!IS_ERR_OR_NULL(sc->otg_rdev)){
    	regulator_unregister(sc->otg_rdev);
		sc->otg_rdev = NULL;
	}


    if(!IS_ERR_OR_NULL(sc->charger)){
    	power_supply_unregister(sc->charger);
		sc->charger = NULL;
	}

    mutex_destroy(&sc->lock);

err:
    return 0;
}

static void sc89890h_master_charger_shutdown(struct i2c_client *client)
{
    int ret = 0;

	struct sc89890h_device *sc = i2c_get_clientdata(client);
    ret = sc89890h_master_disable_charger(sc);
    if (ret) {
        M_SC_LOGE("Failed to disable charger, ret = %d\n", ret);
    }

	ret = regmap_update_bits(sc->regmap, SC89890H_CHRG_SYSTEM_CONTROL1,
		SC89890H_CHRG_OTG_EN_MASK,SC89890H_CHRG_OTG_DISABLE << SC89890H_CHRG_OTG_EN_SHIFT);

    M_SC_LOGE("sc89890h_master_charger_shutdown\n");
}

static const struct i2c_device_id sc89890h_master_i2c_ids[] = {
	{ "sc89890h_m", 0 },
	{},
};
MODULE_DEVICE_TABLE(i2c, sc89890h_master_i2c_ids);

static const struct of_device_id sc89890h_master_of_match[] = {
	{ .compatible = "sc,sc89890h_m", },
	{ },
};
MODULE_DEVICE_TABLE(of, sc89890h_master_of_match);

static struct i2c_driver sc89890h_master_driver = {
	.driver = {
		.name = "sc89890h-master-charger",
		.of_match_table = sc89890h_master_of_match,
	},
	.probe = sc89890h_master_probe,
	.remove = sc89890h_master_charger_remove,
	.shutdown = sc89890h_master_charger_shutdown,
	.id_table = sc89890h_master_i2c_ids,
};
module_i2c_driver(sc89890h_master_driver);
MODULE_AUTHOR("southchip<Aiden-yu@southchip.com>");
MODULE_DESCRIPTION("sc89890h master charger driver");
MODULE_LICENSE("GPL v2");
