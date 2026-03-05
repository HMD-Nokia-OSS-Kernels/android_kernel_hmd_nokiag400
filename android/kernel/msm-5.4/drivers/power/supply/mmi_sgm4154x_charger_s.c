// SPDX-License-Identifier: GPL-2.0
// SGM4154x driver version 2021-08-05-002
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

#include <linux/acpi.h>
#include <linux/gpio.h>
#include <linux/of_gpio.h>

#include "mmi_sgm4154x_charger.h"
#include "debug_log.h"
#include "mmi_charger.h"


#define SLAVE_CHARGE
#define SGM4154X_SLAVE_CUSTOM
// #define SGM4154X_SLAVE_IRQ_ENABLED

#ifdef SGM4154X_SLAVE_CUSTOM
static bool sgm4154x_dpdm_detect_is_done(struct sgm4154x_device * sgm);
struct sgm4154x_device *static_sgm;
extern int charger_load_status;
#endif

#define WATCHDOG_DISABLE 0

static void sgm4154x_slave_dump_register(struct sgm4154x_device * sgm);

static struct power_supply_desc sgm4154x_power_supply_desc;
static struct reg_default sgm4154x_reg_defs[] = {
	{SGM4154x_CHRG_CTRL_0, 0x0a},
	{SGM4154x_CHRG_CTRL_1, 0x1a},
	{SGM4154x_CHRG_CTRL_2, 0x88},
	{SGM4154x_CHRG_CTRL_3, 0x22},
	{SGM4154x_CHRG_CTRL_4, 0x58},
	{SGM4154x_CHRG_CTRL_5, 0x9f},
	{SGM4154x_CHRG_CTRL_6, 0xe6},
	{SGM4154x_CHRG_CTRL_7, 0x4c},
    {SGM4154x_CHRG_STAT,   0x00},
	{SGM4154x_CHRG_FAULT,  0x00},
	{SGM4154x_CHRG_CTRL_a, 0x00},
	{SGM4154x_CHRG_CTRL_b, 0x64},
	{SGM4154x_CHRG_CTRL_c, 0x75},
	{SGM4154x_CHRG_CTRL_d, 0x00},
	{SGM4154x_INPUT_DET,   0x00},
	{SGM4154x_CHRG_CTRL_f, 0x00},
};

/* SGM4154x REG06 BOOST_LIM[5:4], uV */
static const unsigned int BOOST_VOLT_LIMIT[] = {
	4850000, 5000000, 5150000, 5300000
};
 /* SGM4154x REG02 BOOST_LIM[7:7], uA */
#if defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)
static const unsigned int BOOST_CURRENT_LIMIT[] = {
	1200000, 2000000
};
#else
static const unsigned int BOOST_CURRENT_LIMIT[] = {
	500000, 1200000
};
#endif

//static enum SGM4154x_VREG_FT {
enum SGM4154x_VREG_FT {
	VREG_FT_DISABLE,
	VREG_FT_UP_8mV,
	VREG_FT_DN_8mV,
	VREG_FT_DN_16mV,
};

//static enum SGM4154x_VINDPM_OS {
enum SGM4154x_VINDPM_OS {
	VINDPM_OS_3900mV,
	VINDPM_OS_5900mV,
	VINDPM_OS_7500mV,
	VINDPM_OS_10500mV,
};

//static enum power_supply_usb_type sgm4154x_slave_usb_type[] = {
enum power_supply_usb_type sgm4154x_slave_usb_type[] = {
	POWER_SUPPLY_USB_TYPE_UNKNOWN,
	POWER_SUPPLY_USB_TYPE_SDP,
	POWER_SUPPLY_USB_TYPE_DCP,
	POWER_SUPPLY_USB_TYPE_CDP,
};

#ifndef SLAVE_CHARGE
static int sgm4154x_slave_usb_notifier(struct notifier_block *nb, unsigned long val,
				void *priv)
{
	struct sgm4154x_device *sgm =
			container_of(nb, struct sgm4154x_device, usb_nb);

	sgm->usb_event = val;

	queue_work(system_power_efficient_wq, &sgm->usb_work);

	return NOTIFY_OK;
}

static void sgm4154x_slave_usb_work(struct work_struct *data)
{
	struct sgm4154x_device *sgm =
			container_of(data, struct sgm4154x_device, usb_work);

	switch (sgm->usb_event) {
	case USB_EVENT_ID:
		break;

	case USB_EVENT_NONE:
		power_supply_changed(sgm->charger);
		break;
	}

	return;

	dev_err(sgm->dev, "Error switching to charger mode.\n");
}
#endif
static int sgm4154x_get_term_curr(struct sgm4154x_device *sgm)
{
	int ret;
	int reg_val;
	int offset = SGM4154x_TERMCHRG_I_MIN_uA;

	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_3, &reg_val);
	if (ret)
		return ret;

	reg_val &= SGM4154x_TERMCHRG_CUR_MASK;
	reg_val = reg_val * SGM4154x_TERMCHRG_CURRENT_STEP_uA + offset;
	return reg_val;
}

static int sgm4154x_get_prechrg_curr(struct sgm4154x_device *sgm)
{
	int ret;
	int reg_val;
	int offset = SGM4154x_PRECHRG_I_MIN_uA;

	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_3, &reg_val);
	if (ret)
		return ret;

	reg_val = (reg_val&SGM4154x_PRECHRG_CUR_MASK)>>4;
	reg_val = reg_val * SGM4154x_PRECHRG_CURRENT_STEP_uA + offset;
	return reg_val;
}

static int sgm4154x_slave_rerun_apsd(struct sgm4154x_device *sgm)
{
	return regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_7,
				  IINDET_EN_MASK, IINDET_EN);
}

static int sgm4154x_get_ichg_curr(struct sgm4154x_device *sgm)
{
	int ret;
	int ichg;

	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_2, &ichg);
	if (ret)
		return ret;

	ichg &= SGM4154x_ICHRG_CUR_MASK;

	return ichg * SGM4154x_ICHRG_CURRENT_STEP_uA;
}

static int sgm4154x_set_term_curr(struct sgm4154x_device *sgm, int term_current)
{
	int reg_val;
	int offset = SGM4154x_TERMCHRG_I_MIN_uA;

	if (term_current < SGM4154x_TERMCHRG_I_MIN_uA)
		term_current = SGM4154x_TERMCHRG_I_MIN_uA;
	else if (term_current > SGM4154x_TERMCHRG_I_MAX_uA)
		term_current = SGM4154x_TERMCHRG_I_MAX_uA;

	reg_val = (term_current - offset) / SGM4154x_TERMCHRG_CURRENT_STEP_uA;

	return regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_3,
				  SGM4154x_TERMCHRG_CUR_MASK, reg_val);
}

static int sgm4154x_set_prechrg_curr(struct sgm4154x_device *sgm, int pre_current)
{
	int reg_val;
	int offset = SGM4154x_PRECHRG_I_MIN_uA;

	if (pre_current < SGM4154x_PRECHRG_I_MIN_uA)
		pre_current = SGM4154x_PRECHRG_I_MIN_uA;
	else if (pre_current > SGM4154x_PRECHRG_I_MAX_uA)
		pre_current = SGM4154x_PRECHRG_I_MAX_uA;

	reg_val = (pre_current - offset) / SGM4154x_PRECHRG_CURRENT_STEP_uA;
	reg_val = reg_val << 4;
	return regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_3,
				  SGM4154x_PRECHRG_CUR_MASK, reg_val);
}

static int sgm4154x_set_ichrg_curr(struct sgm4154x_device *sgm, int chrg_curr)
{
	int ret;
	int reg_val;

	if (chrg_curr < SGM4154x_ICHRG_I_MIN_uA)
		chrg_curr = SGM4154x_ICHRG_I_MIN_uA;
	else if ( chrg_curr > sgm->init_data.max_ichg)
		chrg_curr = sgm->init_data.max_ichg;

	reg_val = chrg_curr / SGM4154x_ICHRG_CURRENT_STEP_uA;

	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_2,
				  SGM4154x_ICHRG_CUR_MASK, reg_val);

	return ret;
}

static int sgm4154x_set_chrg_volt(struct sgm4154x_device *sgm, int chrg_volt)
{
	int ret;
	int reg_val;

	if (chrg_volt < SGM4154x_VREG_V_MIN_uV)
		chrg_volt = SGM4154x_VREG_V_MIN_uV;
	else if (chrg_volt > sgm->init_data.max_vreg)
		chrg_volt = sgm->init_data.max_vreg;


	reg_val = (chrg_volt-SGM4154x_VREG_V_MIN_uV) / SGM4154x_VREG_V_STEP_uV;
	reg_val = reg_val<<3;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_4,
				  SGM4154x_VREG_V_MASK, reg_val);

	return ret;
}

static int sgm4154x_get_chrg_volt(struct sgm4154x_device *sgm)
{
	int ret;
	int vreg_val, chrg_volt = 4352000;

	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_4, &vreg_val);
	if (ret)
		return ret;

	vreg_val = (vreg_val & SGM4154x_VREG_V_MASK)>>3;

	if (15 == vreg_val)
		chrg_volt = 4352000; //default
	else if (vreg_val < 25)	
		chrg_volt = vreg_val*SGM4154x_VREG_V_STEP_uV + SGM4154x_VREG_V_MIN_uV;	

	return chrg_volt;
}

#if defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)
static int sgm4154x_enable_qc20_hvdcp_9v(struct sgm4154x_device *sgm)
{
	int ret;
	int dp_val, dm_val;
	
	//dp and dm connected,dp 0.6V dm 0.6V
    dp_val = 0x2<<3;
    ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DP_VSEL_MASK, dp_val); //dp 0.6V
    if (ret)
        return ret;
	
	dm_val = 0x2<<1;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DM_VSEL_MASK, dm_val); //dm 0.6V
    if (ret)
        return ret;
    mdelay(1000);
	
	dm_val = 0x2;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DM_VSEL_MASK, dm_val); //dm 0V
	mdelay(1);
	// dp 3.3v and dm 0.6v out 9V
	dp_val = SGM4154x_DP_VSEL_MASK;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DP_VSEL_MASK, dp_val); //dp 3.3v
	if (ret)
		return ret;
	//mdelay(1250);
	
	dm_val = 0x2<<1;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DM_VSEL_MASK, dm_val); //dm 0.6v
	
	return ret;
}

static int sgm4154x_enable_qc20_hvdcp_12v(struct sgm4154x_device *sgm)
{
	int ret;
	int dp_val, dm_val;
	
	//dp and dm connected,dp 0.6V dm 0.6V
    dp_val = 0x2<<3;
    ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DP_VSEL_MASK, dp_val); //dp 0.6V
    if (ret)
        return ret;
	
	dm_val = 0x2<<1;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DM_VSEL_MASK, dm_val); //dm 0.6V
    if (ret)
        return ret;
    mdelay(1000);

    dm_val = 0x2;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DM_VSEL_MASK, dm_val); //dm 0V
	mdelay(1);
	// dp 0.6v and dm 0.6v out 12V
	dp_val = 0x2<<3;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DP_VSEL_MASK, dp_val); //dp 0.6v
	if (ret)
		return ret;
	//mdelay(1250);
	
	dm_val = 0x2<<1;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DM_VSEL_MASK, dm_val); //dm 0.6v
	
	return ret;
}

/* step 1. entry QC3.0 mode
   step 2. up or down 200mv 
   step 3. retry step 2 */
static int sgm4154x_enable_qc30_hvdcp(struct sgm4154x_device *sgm)
{
	int ret;
	int dp_val, dm_val;
	
	dp_val = 0x2<<3;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DP_VSEL_MASK, dp_val); //dp 0.6v
	if (ret)
		return ret;
	
	dm_val = 0x2<<1;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DM_VSEL_MASK, dm_val); //dm 0.6V
    if (ret)
        return ret;
    mdelay(1000);
	
	dm_val = 0x2;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DM_VSEL_MASK, dm_val); //dm 0V
	mdelay(1);
	
	dm_val = SGM4154x_DM_VSEL_MASK;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DM_VSEL_MASK, dm_val); //dm 3.3v		

	return ret;
}

// Must enter 3.0 mode to call ,otherwise cannot step correctly.
static int sgm4154x_qc30_step_up_vbus(struct sgm4154x_device *sgm)
{
	int ret;
	int dp_val;
	
	//  dm 3.3v to dm 0.6v  step up 200mV when IC is QC3.0 mode
	dp_val = SGM4154x_DP_VSEL_MASK;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DP_VSEL_MASK, dp_val); //dp 3.3v
	if (ret)
		return ret;
	
	dp_val = 0x2<<3;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DP_VSEL_MASK, dp_val); //dp 0.6v
	if (ret)
		return ret;	
	
	udelay(100);
	return ret;
}

// Must enter 3.0 mode to call ,otherwise cannot step correctly.
static int sgm4154x_qc30_step_down_vbus(struct sgm4154x_device *sgm)
{
	int ret;	
	int dm_val;
	
	// dp 0.6v and dm 0.6v step down 200mV when IC is QC3.0 mode
	dm_val = 0x2<<1;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DM_VSEL_MASK, dm_val); //dm 0.6V
    if (ret)
        return ret;	
	
	dm_val = SGM4154x_DM_VSEL_MASK;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_d,
				  SGM4154x_DM_VSEL_MASK, dm_val); //dm 3.3v
	udelay(100);	

	return ret;
}
#endif

// fine tuning termination voltage,to Improve accuracy
static int sgm4154x_vreg_fine_tuning(struct sgm4154x_device *sgm,enum SGM4154x_VREG_FT ft)
{
	int ret;	
	int reg_val;
	
	switch(ft) {
		case VREG_FT_DISABLE:			
			reg_val = 0;
			break;

		case VREG_FT_UP_8mV:			
			reg_val = SGM4154x_VREG_FT_UP_8mV;
			break;

		case VREG_FT_DN_8mV:			
			reg_val = SGM4154x_VREG_FT_DN_8mV;
			break;

		case VREG_FT_DN_16mV:			
			reg_val = SGM4154x_VREG_FT_DN_16mV;
			break;

		default:
			reg_val = 0;
			break;
	}
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_f,
				  SGM4154x_VREG_FT_MASK, reg_val);
	S_SGM_LOGE("reg_val:%d\n",reg_val);	

	return ret;
}

static int sgm4154x_get_vindpm_offset_os(struct sgm4154x_device *sgm)
{
	int ret;
	int reg_val;

	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_f, &reg_val);
	if (ret)
		return ret;	

	reg_val = reg_val & SGM4154x_VINDPM_OS_MASK;	

	return reg_val;
}

static int sgm4154x_set_vindpm_offset_os(struct sgm4154x_device *sgm,enum SGM4154x_VINDPM_OS offset_os)
{
	int ret;	
	
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_f,
				  SGM4154x_VINDPM_OS_MASK, offset_os);
	
	if (ret){
		S_SGM_LOGE("fail\n");
		return ret;
	}
	
	return ret;
}

#ifdef SGM4154X_SLAVE_CUSTOM

static int sgm4154x_select_vindpm_offset_os(struct sgm4154x_device *sgm,int vindpm)
{
	int ret;
	enum SGM4154x_VINDPM_OS temp = VINDPM_OS_3900mV;
	
	if(vindpm < 5900000)
		temp = VINDPM_OS_3900mV;
	else if(vindpm < 7500000)
		temp = VINDPM_OS_5900mV;
	else if(vindpm < 10500000)
		temp = VINDPM_OS_7500mV;
	else if(vindpm <= 12000000)
		temp = VINDPM_OS_10500mV;

	ret = sgm4154x_set_vindpm_offset_os(sgm,temp);
	if(ret){
		S_SGM_LOGE("fail..\n");
		return ret;
	}

	return ret;
}

#endif

static int sgm4154x_set_input_volt_lim(struct sgm4154x_device *sgm, int vindpm)
{
	int ret;
	int offset = 0;
	int vlim;
	int temp;

	if (vindpm < SGM4154x_VINDPM_V_MIN_uV ||
	    vindpm > SGM4154x_VINDPM_V_MAX_uV)
 		return -EINVAL;
		
	temp = sgm4154x_get_vindpm_offset_os(sgm);
	if (0 == temp)
		offset = 3900000; //uv
	else if (1 == temp)
		offset = 5900000; //uv
	else if (2 == temp)
		offset = 7500000; //uv
	else if (3 == temp)
		offset = 10500000; //uv
	
	vlim = (vindpm - offset) / SGM4154x_VINDPM_STEP_uV;
	if(vlim < 0){
		S_SGM_LOGE("vlim value is invalid..\n");
		return 1;
	}

	vlim &= 0x0F;

	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_6,
				  SGM4154x_VINDPM_V_MASK, vlim); 

	return ret;
}

static int sgm4154x_get_input_volt_lim(struct sgm4154x_device *sgm)
{
	int ret;
	int offset = 0;
	int vlim;
	int temp;

	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_6, &vlim);
	if (ret)
		return ret;
	
	temp = sgm4154x_get_vindpm_offset_os(sgm);
	if (0 == temp)
		offset = 3900000; //uv
	else if (1 == temp)
		offset = 5900000;
	else if (2 == temp)
		offset = 7500000;
	else if (3 == temp)
		offset = 10500000;
	
	vlim = offset + (vlim & 0x0F) * SGM4154x_VINDPM_STEP_uV;
	return vlim;
}

static int sgm4154x_set_input_curr_lim(struct sgm4154x_device *sgm, int iindpm)
{
	int ret;
	int reg_val = 0;	

	S_SGM_LOGE("set curr lim = %d",iindpm);
	
	if (iindpm < SGM4154x_IINDPM_I_MIN_uA ||
			iindpm > SGM4154x_IINDPM_I_MAX_uA)
		return -EINVAL;
	
	if (iindpm > SGM4154x_IINDPM_I_MAX_uA)
		reg_val = 0x1F;
	else if (iindpm >= SGM4154x_IINDPM_I_MIN_uA && iindpm <= 3100000)//default
		reg_val = (iindpm-SGM4154x_IINDPM_I_MIN_uA) / SGM4154x_IINDPM_STEP_uA;
	else if (iindpm > 3100000 && iindpm < SGM4154x_IINDPM_I_MAX_uA)
		return -EINVAL;

	return ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_0,
				  SGM4154x_IINDPM_I_MASK, reg_val);
}

static int sgm4154x_get_input_curr_lim(struct sgm4154x_device *sgm)
{
	int ret;	
	int ilim;

	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_0, &ilim);
	if (ret)
		return ret;
	if (SGM4154x_IINDPM_I_MASK == (ilim & SGM4154x_IINDPM_I_MASK))
		return SGM4154x_IINDPM_I_MAX_uA;

	ilim = (ilim & SGM4154x_IINDPM_I_MASK)*SGM4154x_IINDPM_STEP_uA + SGM4154x_IINDPM_I_MIN_uA;

	return ilim;
}

#if 1

static int sgm4154x_watchdog_is_enable(struct sgm4154x_device *sgm, bool *is_enable)
{
	int ret;
	int reg_val = 0;

	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_5, &reg_val);

	if ((reg_val & SGM4154x_WDT_TIMER_MASK) == 0) {
		*is_enable = 0;
	} else {
		*is_enable = 1;
	}

	return ret;
}


static int sgm4154x_set_watchdog_timer(struct sgm4154x_device *sgm, int time)
{
	int ret;
	u8 reg_val = 0;

	if (time == 0)
		reg_val = SGM4154x_WDT_TIMER_DISABLE;
	else if (time == 40)
		reg_val = SGM4154x_WDT_TIMER_40S;
	else if (time == 80)
		reg_val = SGM4154x_WDT_TIMER_80S;
	else
		reg_val = SGM4154x_WDT_TIMER_160S;	

	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_5,
				SGM4154x_WDT_TIMER_MASK, reg_val);

	return ret;
}

static int sgm4154x_set_wdt_rst(struct sgm4154x_device *sgm, bool is_rst)
{
	int val = 0;

	if (is_rst)
		val = SGM4154x_WDT_RST_MASK;
	else
		val = 0;
	return regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_1,
				  SGM4154x_WDT_RST_MASK, val);
}
#endif

static int sgm4154x_get_state(struct sgm4154x_device *sgm,
			     struct sgm4154x_state *state)
{
	int chrg_stat;
	int fault;
	int chrg_param_0,chrg_param_1,chrg_param_2;
	int ret;


	bool wtd_is_enable = 0;
	ret = sgm4154x_watchdog_is_enable(sgm, &wtd_is_enable);
	if (wtd_is_enable) {
		ret = sgm4154x_set_watchdog_timer(sgm,WATCHDOG_DISABLE);  //disable WTDOS
	}


	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_STAT, &chrg_stat);
	if (ret){
		ret = regmap_read(sgm->regmap, SGM4154x_CHRG_STAT, &chrg_stat);
		if (ret){
			S_SGM_LOGE("read SGM4154x_CHRG_STAT fail\n");
			return ret;
		}
	}

	state->chrg_type = chrg_stat & SGM4154x_VBUS_STAT_MASK;
	state->chrg_stat = chrg_stat & SGM4154x_CHG_STAT_MASK;
	state->online = !!(chrg_stat & SGM4154x_PG_STAT);
	state->therm_stat = !!(chrg_stat & SGM4154x_THERM_STAT);
	state->vsys_stat = !!(chrg_stat & SGM4154x_VSYS_STAT);
	
	S_SGM_LOGE("chrg_type = %d,chrg_stat = %d online = %d\n",state->chrg_type,state->chrg_stat,state->online);
	

	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_FAULT, &fault);
	if (ret){
		S_SGM_LOGE("read SGM4154x_CHRG_FAULT fail\n");
		return ret;
	}
	state->chrg_fault = fault;	
	state->ntc_fault = fault & SGM4154x_TEMP_MASK;
	state->health = state->ntc_fault;

	if (!!fault){
		S_SGM_LOGE("sgm_fault =%d\n",fault);
	}


	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_0, &chrg_param_0);
	if (ret){
		S_SGM_LOGE("read SGM4154x_CHRG_CTRL_0 fail\n");
		return ret;
	}
	state->hiz_en = !!(chrg_param_0 & SGM4154x_HIZ_EN);
	
	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_5, &chrg_param_1);
	if (ret){
		S_SGM_LOGE("read SGM4154x_CHRG_CTRL_5 fail\n");
		return ret;
	}
	state->term_en = !!(chrg_param_1 & SGM4154x_TERM_EN);
	
	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_a, &chrg_param_2);
	if (ret){
		S_SGM_LOGE("read SGM4154x_CHRG_CTRL_a fail\n");
		return ret;
	}
	state->vbus_gd = !!(chrg_param_2 & SGM4154x_VBUS_GOOD);

	S_SGM_LOGE("vbus_gd = %d, hiz = %d",state->vbus_gd,state->hiz_en);

	return 0;
}

static int sgm4154x_set_hiz_en(struct sgm4154x_device *sgm, bool hiz_en)
{
	int reg_val;

	dev_notice(sgm->dev, "%s:%d", __func__, hiz_en);
	reg_val = hiz_en ? SGM4154x_HIZ_EN : 0;

	return regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_0,
				  SGM4154x_HIZ_EN, reg_val);
}

static int sgm4154x_enable_charger(struct sgm4154x_device *sgm)
{
    int ret;
    S_SGM_LOGE("\n");
    ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_1, SGM4154x_CHRG_EN,
                     SGM4154x_CHRG_EN);
	
    return ret;
}

static int sgm4154x_disable_charger(struct sgm4154x_device *sgm)
{
    int ret;
    pr_info("sgm4154x_disable_charger\n");
    ret =
        regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_1, SGM4154x_CHRG_EN,
                     0);
    return ret;
}

int sgm4154x_slave_get_charger_output_power(struct sgm4154x_device *sgm)
{
    int ret;
	int i = 0x1F;
	int j = 0;
	int vlim;
	int ilim;
	int temp;
	int offset = 0;
	int output_volt;
	int output_curr;
	float o_i,o_v;

    ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_6, &vlim); //read default setting to save
	if (ret){
		S_SGM_LOGE("read SGM4154x_CHRG_CTRL_6 fail\n");
		return ret;
	}
	
	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_0, &ilim); //read default setting to save
	if (ret){
		S_SGM_LOGE("read SGM4154x_CHRG_CTRL_0 fail\n");
		return ret;
	}
	
	
	regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_6,
				  SGM4154x_VINDPM_V_MASK, 0);
	while(i--){
		
		regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_0,
				  SGM4154x_IINDPM_I_MASK, i);
		mdelay(50);
		ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_a, &temp);
		if (ret){
			S_SGM_LOGE("read SGM4154x_CHRG_CTRL_a fail\n");
			return ret;
		}
		if (1 == (temp&0x20)){
			output_curr = 100 + i*100; //mA
			if (0x1F == i)
				output_curr = 3800;	      //mA
		}			
	}
	
	regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_0,
				  SGM4154x_IINDPM_I_MASK, SGM4154x_IINDPM_I_MASK);
	for(j = 0;j <= 0xF;j ++)
	{
		regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_6,
				  SGM4154x_VINDPM_V_MASK, j);
		
		mdelay(10);
		ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_a, &temp);
		if (ret){
			S_SGM_LOGE("read SGM4154x_CHRG_CTRL_a fail\n");
			return ret;
		}
		
		if (1 == (temp&0x40)){
			
			temp = sgm4154x_get_vindpm_offset_os(sgm);
			if (0 == temp)
				offset = 3900;  //mv
			else if (1 == temp)
				offset = 5900;  //mv
			else if (2 == temp)
				offset = 7500;  //mv
			else if (3 == temp)
				offset = 10500; //mv
			output_volt = offset + j*100; //mv			
		}
		
	}	
	o_i = output_curr;
	o_v = output_volt;
    return o_i * o_v;
}
EXPORT_SYMBOL_GPL(sgm4154x_slave_get_charger_output_power);

static int sgm4154x_set_vac_ovp(struct sgm4154x_device *sgm)
{
	int reg_val;

	dev_notice(sgm->dev, "%s", __func__);
	reg_val = 0xFF & SGM4154x_VAC_OVP_MASK;

	return regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_6,
				  SGM4154x_VAC_OVP_MASK, reg_val);
}

static int sgm4154x_set_recharge_volt(struct sgm4154x_device *sgm, int recharge_volt)
{
	int reg_val;
	dev_notice(sgm->dev, "%s:%d", __func__, recharge_volt);
	reg_val = (recharge_volt - SGM4154x_VRECHRG_OFFSET_mV) / SGM4154x_VRECHRG_STEP_mV;

	return regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_4,
				  SGM4154x_VRECHARGE, reg_val);
}

#if defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)
static int get_charger_type(struct sgm4154x_device * sgm)
{
	enum power_supply_usb_type usb_type;
	switch(sgm->state.chrg_type) {
		case SGM4154x_USB_SDP:
			sgm4154x_power_supply_desc.type = POWER_SUPPLY_TYPE_USB;
			usb_type = POWER_SUPPLY_USB_TYPE_SDP;
			break;

		case SGM4154x_USB_CDP:
			sgm4154x_power_supply_desc.type = POWER_SUPPLY_TYPE_USB_CDP;
			usb_type = POWER_SUPPLY_USB_TYPE_CDP;
			break;

		case SGM4154x_USB_DCP:
			sgm4154x_power_supply_desc.type = POWER_SUPPLY_TYPE_USB_DCP;
			usb_type = POWER_SUPPLY_USB_TYPE_DCP;
			break;

		case SGM4154x_NON_STANDARD:
			sgm4154x_power_supply_desc.type = POWER_SUPPLY_TYPE_UNKNOWN;
			usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
			break;

		default:
			sgm4154x_power_supply_desc.type = POWER_SUPPLY_TYPE_UNKNOWN;
			usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
			break;
	}
	S_SGM_LOGE("psy.type:%d,usb_type:%d\n",sgm4154x_power_supply_desc.type,usb_type);
	return usb_type;
}
#endif
static int sgm4154x_slave_property_is_writeable(struct power_supply *psy,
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
	//case POWER_SUPPLY_PROP_CHARGING_ENABLED:
	//	break;;
	default:
		return -EINVAL;
	}
	return ret;
}

static int sgm4154x_slave_charger_set_property(struct power_supply *psy,
		enum power_supply_property prop,
		const union power_supply_propval *val)
{
	struct sgm4154x_device *sgm = static_sgm;
	int ret = -EINVAL;

	switch (prop) {
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		ret = sgm4154x_set_input_curr_lim(sgm, val->intval);
		break; 
/*	case POWER_SUPPLY_PROP_CHARGING_ENABLED:
		if (val->intval)
			ret = sgm4154x_enable_charger(sgm);
		else
			ret = sgm4154x_disable_charger(sgm);
		break;*/
	case POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT:
		ret = sgm4154x_set_input_volt_lim(sgm, val->intval);
		break;
	default:
		return -EINVAL;
	}

	return ret;
}



static int sgm4154x_slave_charger_get_property(struct power_supply *psy,
				enum power_supply_property psp,
				union power_supply_propval *val)
{
	struct sgm4154x_device *sgm = static_sgm;
	struct sgm4154x_state state;
	int ret = 0;

	mutex_lock(&sgm->lock);
	//ret = sgm4154x_get_state(sgm, &state);
	state = sgm->state;
	mutex_unlock(&sgm->lock);
	if (ret)
		return ret;

	switch (psp) {
	case POWER_SUPPLY_PROP_STATUS:
		if (!state.chrg_type || (state.chrg_type == SGM4154x_OTG_MODE))
			val->intval = POWER_SUPPLY_STATUS_DISCHARGING;
		else if (!state.chrg_stat)
			val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
		else if (state.chrg_stat == SGM4154x_TERM_CHRG)
			val->intval = POWER_SUPPLY_STATUS_FULL;
		else
			val->intval = POWER_SUPPLY_STATUS_CHARGING;
		break;
	case POWER_SUPPLY_PROP_CHARGE_TYPE:
		switch (state.chrg_stat) {		
		case SGM4154x_PRECHRG:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
			break;
		case SGM4154x_FAST_CHRG:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_FAST;
			break;		
		case SGM4154x_TERM_CHRG:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
			break;
		case SGM4154x_NOT_CHRGING:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_NONE;
			break;
		default:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_UNKNOWN;
		}
		break;
	case POWER_SUPPLY_PROP_MANUFACTURER:
		val->strval = SGM4154x_MANUFACTURER;
		break;

	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = SGM4154x_NAME;
		break;

	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = state.online;
		break;
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = state.vbus_gd;
		break;
	case POWER_SUPPLY_PROP_TYPE:
		val->intval = sgm4154x_power_supply_desc.type;
		break;
	case POWER_SUPPLY_PROP_USB_TYPE:
		val->intval = get_charger_type(sgm);
		break;

	case POWER_SUPPLY_PROP_HEALTH:
		if (state.chrg_fault & 0xF8)
			val->intval = POWER_SUPPLY_HEALTH_OVERVOLTAGE;
		else
			val->intval = POWER_SUPPLY_HEALTH_GOOD;

		switch (state.health) {
		case SGM4154x_TEMP_HOT:
			val->intval = POWER_SUPPLY_HEALTH_HOT;
			break;
		case SGM4154x_TEMP_WARM:
			val->intval = POWER_SUPPLY_HEALTH_WARM;
			break;
		case SGM4154x_TEMP_COOL:
			val->intval = POWER_SUPPLY_HEALTH_COOL;
			break;
		case SGM4154x_TEMP_COLD:
			val->intval = POWER_SUPPLY_HEALTH_COLD;
			break;
		}
		break;

	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		//val->intval = state.vbus_adc;
		break;

	case POWER_SUPPLY_PROP_CURRENT_NOW:
		//val->intval = state.ibus_adc;
		break;

	case POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT:
		ret = sgm4154x_get_input_volt_lim(sgm);
		if (ret < 0)
			return ret;

		val->intval = ret;
		break;

	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		ret = sgm4154x_get_input_curr_lim(sgm);
		if (ret < 0)
			return ret;

		val->intval = ret;
		break;

/*	case POWER_SUPPLY_PROP_CHARGING_ENABLED:
		val->intval = !state.hiz_en;
		break;*/

	default:
		return -EINVAL;
	}

	return ret;
}

/****************************************************************/
/**********************set chg functions ************************/
/****************************************************************/
static int set_sgm_charger_master_rerun_apsd(void)
{
	return sgm4154x_slave_rerun_apsd(static_sgm);
}
static int set_sgm_charger_slave_enable_charger(void)
{
	return sgm4154x_enable_charger(static_sgm);
}
static int set_sgm_charger_slave_disable_charger(void)
{
	return sgm4154x_disable_charger(static_sgm);
}
static int set_sgm_charger_slave_hiz_en(bool ctl)
{
	return sgm4154x_set_hiz_en(static_sgm, ctl);
}
static int set_sgm_charger_slave_input_curr_lim(int iindpm)
{
	return sgm4154x_set_input_curr_lim(static_sgm, iindpm);
}
static int set_sgm_charger_slave_input_volt_lim(int vindpm)
{
	sgm4154x_select_vindpm_offset_os(static_sgm, vindpm);
	return sgm4154x_set_input_volt_lim(static_sgm, vindpm);
}
static int set_sgm_charger_slave_ichrg_curr(int chrg_curr)
{
	return sgm4154x_set_ichrg_curr(static_sgm, chrg_curr);
}
static int set_sgm_charger_slave_term_curr(int chrg_curr)
{
	return sgm4154x_set_term_curr(static_sgm, chrg_curr);
}
static int set_sgm_charger_slave_prechrg_curr(int chrg_curr)
{
	return sgm4154x_set_prechrg_curr(static_sgm, chrg_curr);
}
static int set_sgm_charger_slave_chrg_volt(int uV)
{
	int ret = 0;
	if(uV == 4450000){
		ret = sgm4154x_set_chrg_volt(static_sgm, SGM4154x_VREG_V_DEF_uV);
		ret = sgm4154x_vreg_fine_tuning(static_sgm, VREG_FT_DN_16mV);
	} else if(uV == 4200000){
		ret = sgm4154x_set_chrg_volt(static_sgm, SGM4154x_VREG_V_HIGH_TEMP);
		ret = sgm4154x_vreg_fine_tuning(static_sgm,VREG_FT_DN_16mV);
	}else {
		S_SGM_LOGE("invalid num; select:4.45v or 4.2v; \n");
	}
	return ret;
}
/****************************************************************/
/**********************get chg functions ************************/
/****************************************************************/
static int get_sgm_charger_slave_detect_is_done(void)
{
	return sgm4154x_dpdm_detect_is_done(static_sgm);
}
static int get_sgm_charger_slave_input_curr_lim(void)
{
	return sgm4154x_get_input_curr_lim(static_sgm);
}
static int get_sgm_charger_slave_ichrg_curr(void)
{
	return sgm4154x_get_ichg_curr(static_sgm);
}
static int get_sgm_charger_slave_input_volt_lim(void)
{
	return sgm4154x_get_input_volt_lim(static_sgm);
}
static int get_sgm_charger_slave_charger_output_power(void)
{
	return sgm4154x_slave_get_charger_output_power(static_sgm);
}
static int get_sgm_charger_slave_sgm4154x_get_state(void)
{
	return sgm4154x_get_state(static_sgm, &static_sgm->state);
}
static int get_sgm_charger_slave_chrg_volt(void)
{
	return sgm4154x_get_chrg_volt(static_sgm);
}

void get_sgm_chg_slave_ic_register(void)
{
	sgm4154x_slave_dump_register(static_sgm);
}

static int get_sgm_charger_slave_prechrg_curr(void)
{
	return sgm4154x_get_prechrg_curr(static_sgm);
}
static int get_sgm_charger_slave_term_curr(void)
{
	return sgm4154x_get_term_curr(static_sgm);
}
/****************************************************************/
/************************psy functions **************************/
/****************************************************************/
static int get_sgm_slave_charger_health(void)
{
	int value = 0;
	if (static_sgm->state.chrg_fault & 0xF8)
		value = POWER_SUPPLY_HEALTH_OVERVOLTAGE;
	else
		value = POWER_SUPPLY_HEALTH_GOOD;
	
	switch (static_sgm->state.health) {
	case SGM4154x_TEMP_HOT:
		value = POWER_SUPPLY_HEALTH_HOT;
		break;
	case SGM4154x_TEMP_WARM:
		value = POWER_SUPPLY_HEALTH_WARM;
		break;
	case SGM4154x_TEMP_COOL:
		value = POWER_SUPPLY_HEALTH_COOL;
		break;
	case SGM4154x_TEMP_COLD:
		value = POWER_SUPPLY_HEALTH_COLD;
		break;
	}
	return value;
}

static int get_sgm_slave_charger_online(bool realtime)
{
	int rc = 0, chrg_stat;
	if(realtime){
		rc = regmap_read(static_sgm->regmap, SGM4154x_CHRG_STAT, &chrg_stat);
		if (rc){
			rc = regmap_read(static_sgm->regmap, SGM4154x_CHRG_STAT, &chrg_stat);
			if (rc){
				S_SGM_LOGE("read SGM4154x_CHRG_STAT fail\n");
				return rc;
			}
		}
		rc = !!(chrg_stat & SGM4154x_PG_STAT);
	}else{
		rc = static_sgm->state.online;
	}
	return rc;
}

static int get_sgm_slave_charger_usb_type(void)
{
	return get_charger_type(static_sgm);
}
static int get_sgm_slave_charger_charger_type(void)
{
	int value = 0;
	switch (static_sgm->state.chrg_stat) {
	case SGM4154x_PRECHRG:
		value = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
		break;
	case SGM4154x_FAST_CHRG:
		value = POWER_SUPPLY_CHARGE_TYPE_FAST;
		break;
	case SGM4154x_TERM_CHRG:
		value = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
		break;
	case SGM4154x_NOT_CHRGING:
		value = POWER_SUPPLY_CHARGE_TYPE_NONE;
		break;
	default:
		value = POWER_SUPPLY_CHARGE_TYPE_UNKNOWN;
	}
	return value;
}
static int get_sgm_slave_charger_type(void)
{
	return sgm4154x_power_supply_desc.type;
}
static int get_sgm_slave_charger_charging_enabled(void)
{
	int value = 0;
	if(!static_sgm->state.chrg_en)
		value = 1;
	if(static_sgm->state.hiz_en)
		value = 2;
	return value;
}

/****************************************************************/
/************************qc functions **************************/
/****************************************************************/
static int qc_sgm_charger_enable_qc20_hvdcp_9v(void)
{
	return sgm4154x_enable_qc20_hvdcp_9v(static_sgm);
}
static int qc_sgm_charger_enable_qc20_hvdcp_12v(void)
{
	return sgm4154x_enable_qc20_hvdcp_12v(static_sgm);
}
static int qc_sgm_charger_enable_qc30_hvdcp(void)
{
	return sgm4154x_enable_qc30_hvdcp(static_sgm);
}
static int qc_sgm_charger_qc30_step_up_vbus(void)
{
	return sgm4154x_qc30_step_up_vbus(static_sgm);
}
static int qc_sgm_charger_qc30_step_down_vbus(void)
{
	return sgm4154x_qc30_step_down_vbus(static_sgm);
}
static struct charging_info_ops sgm_charger_info_driver = {
	.charging_info_name = "sgm4154x_slave",
	//psy chg
	.charging_info_get_health = get_sgm_slave_charger_health,
	.charging_info_get_online = get_sgm_slave_charger_online,
	.charging_info_get_usb_type = get_sgm_slave_charger_usb_type,
	.charging_info_get_type= get_sgm_slave_charger_type,
	.charging_info_get_charging_enabled = get_sgm_slave_charger_charging_enabled,
	.charging_info_get_charger_type = get_sgm_slave_charger_charger_type,
	//set chg
	.charging_info_set_rerun_apsd = set_sgm_charger_master_rerun_apsd,
	.charging_info_set_enable_charger = set_sgm_charger_slave_enable_charger,
	.charging_info_set_disable_charger = set_sgm_charger_slave_disable_charger,
	.charging_info_set_hiz_en = set_sgm_charger_slave_hiz_en,
	.charging_info_set_input_curr_lim = set_sgm_charger_slave_input_curr_lim,
	.charging_info_set_input_volt_lim = set_sgm_charger_slave_input_volt_lim,
	.charging_info_set_ichrg_curr = set_sgm_charger_slave_ichrg_curr,
	.charging_info_set_term_curr = set_sgm_charger_slave_term_curr,
	.charging_info_set_prechrg_curr = set_sgm_charger_slave_prechrg_curr,
	.charging_info_set_chrg_volt = set_sgm_charger_slave_chrg_volt,
	//get chg
	.charging_info_get_detect_is_done = get_sgm_charger_slave_detect_is_done,
	.charging_info_get_input_curr_lim = get_sgm_charger_slave_input_curr_lim,
	.charging_info_get_ichrg_curr = get_sgm_charger_slave_ichrg_curr,
	.charging_info_get_input_volt_lim = get_sgm_charger_slave_input_volt_lim,
	.charging_info_get_state = get_sgm_charger_slave_sgm4154x_get_state,
	.charging_info_get_charger_output_power = get_sgm_charger_slave_charger_output_power,
	.charging_info_get_term_curr = get_sgm_charger_slave_term_curr,
	.charging_info_get_prechrg_curr = get_sgm_charger_slave_prechrg_curr,
	.charging_info_get_chrg_volt = get_sgm_charger_slave_chrg_volt,
	.charging_info_get_chg_ic_register = get_sgm_chg_slave_ic_register,
	//qc chg
	.charging_info_enable_qc20_hvdcp_9v = qc_sgm_charger_enable_qc20_hvdcp_9v,
	.charging_info_enable_qc20_hvdcp_12v = qc_sgm_charger_enable_qc20_hvdcp_12v,
	.charging_info_enable_qc30_hvdcp = qc_sgm_charger_enable_qc30_hvdcp,
	.charging_info_set_qc30_step_up_vbus = qc_sgm_charger_qc30_step_up_vbus,
	.charging_info_set_qc30_step_down_vbus = qc_sgm_charger_qc30_step_down_vbus,
};


#if 0
static bool sgm4154x_state_changed(struct sgm4154x_device *sgm,
				  struct sgm4154x_state *new_state)
{
	struct sgm4154x_state old_state;

	mutex_lock(&sgm->lock);
	old_state = sgm->state;
	mutex_unlock(&sgm->lock);

	return (old_state.chrg_status != new_state->chrg_status ||
		old_state.chrg_fault != new_state->chrg_fault	||
		old_state.online != new_state->online		||
		old_state.health != new_state->health	||
		old_state.chrg_type != new_state->chrg_type
		);
}
#endif

static void sgm4154x_slave_dump_register(struct sgm4154x_device * sgm)
{
	int i = 0;
	int reg[SGM4154x_CHRG_CTRL_f + 1] = {0,};

	for(i=0; i<=SGM4154x_CHRG_CTRL_f; i++) {
		regmap_read(sgm->regmap, i, &reg[i]);
		mdelay(1);
	}
	S_SGM_LOGD("[0]%X [1]%X [2]%X [3]%X [4]%X [5]%X [6]%X [7]%X \
	[8]%X [9]%X [a]%X [b]%X [c]%X [d]%X [e]%X [f]%X\n",
		reg[SGM4154x_CHRG_CTRL_0], reg[SGM4154x_CHRG_CTRL_1],
		reg[SGM4154x_CHRG_CTRL_2], reg[SGM4154x_CHRG_CTRL_3],
		reg[SGM4154x_CHRG_CTRL_4], reg[SGM4154x_CHRG_CTRL_5],
		reg[SGM4154x_CHRG_CTRL_6], reg[SGM4154x_CHRG_CTRL_7],
		reg[SGM4154x_CHRG_STAT], reg[SGM4154x_CHRG_FAULT],
		reg[SGM4154x_CHRG_CTRL_a], reg[SGM4154x_CHRG_CTRL_b],
		reg[SGM4154x_CHRG_CTRL_c], reg[SGM4154x_CHRG_CTRL_d],
		reg[SGM4154x_INPUT_DET], reg[SGM4154x_CHRG_CTRL_f]);
}

static bool sgm4154x_dpdm_detect_is_done(struct sgm4154x_device * sgm)
{
	int chrg_stat;
	int ret;

	ret = regmap_read(sgm->regmap, SGM4154x_INPUT_DET, &chrg_stat);
	if(ret) {
		dev_err(sgm->dev, "Check DPDM detecte error\n");
	}

	return (chrg_stat&SGM4154x_DPDM_ONGOING)?true:false;
}

#ifdef SGM4154X_SLAVE_IRQ_ENABLED
static void charger_slave_monitor_work_func(struct work_struct *work)
{
	int ret = 0;
	struct sgm4154x_device * sgm = NULL;
	struct delayed_work *charge_monitor_work = NULL;
	//static u8 last_chg_method = 0;
	struct sgm4154x_state state;
	bool wtd_is_enable = 0;

	charge_monitor_work = container_of(work, struct delayed_work, work);
	if(charge_monitor_work == NULL) {
		S_SGM_LOGE("Cann't get charge_monitor_work\n");
		return ;
	}
	sgm = container_of(charge_monitor_work, struct sgm4154x_device, charge_monitor_work);
	if(sgm == NULL) {
		S_SGM_LOGE("Cann't get sgm \n");
		return ;
	}

	ret = sgm4154x_get_state(sgm, &state);
	mutex_lock(&sgm->lock);
	sgm->state = state;
	mutex_unlock(&sgm->lock);

	if (!sgm->state.online) {
		S_SGM_LOGE("not present vbus_status \n");
		goto OUT;
	}
	sgm4154x_enable_charger(sgm);


	ret = sgm4154x_watchdog_is_enable(sgm, &wtd_is_enable);
	if (wtd_is_enable) {
		ret = sgm4154x_set_watchdog_timer(sgm,WATCHDOG_DISABLE);  //disable WTDOS
	}


	// sgm4154x_slave_dump_register(sgm);

OUT:
	schedule_delayed_work(&sgm->charge_monitor_work, 10*HZ);
}

static void charger_slave_detect_work_func(struct work_struct *work)
{
	struct delayed_work *charge_detect_delayed_work = NULL;
	struct sgm4154x_device * sgm = NULL;
	//static int charge_type_old = 0;
	int curr_in_limit = 0;
	struct sgm4154x_state state;
	int ret;

	charge_detect_delayed_work = container_of(work, struct delayed_work, work);
	if(charge_detect_delayed_work == NULL) {
		S_SGM_LOGE("Cann't get charge_detect_delayed_work\n");
		goto err;
	}
	sgm = container_of(charge_detect_delayed_work, struct sgm4154x_device, charge_detect_delayed_work);
	if(sgm == NULL) {
		S_SGM_LOGE("Cann't get sgm4154x_device\n");
		goto err;
	}

	if (!sgm->charger_wakelock->active)
		__pm_stay_awake(sgm->charger_wakelock);

	ret = sgm4154x_get_state(sgm, &state);
	mutex_lock(&sgm->lock);
	sgm->state = state;	
	mutex_unlock(&sgm->lock);	
	
	if(!sgm->state.vbus_gd) {
		dev_err(sgm->dev, "Vbus not present, disable charge\n");
		sgm4154x_disable_charger(sgm);
		goto err;
	}
	if(!state.online)
	{
		dev_err(sgm->dev, "Vbus not online\n");		
		goto err;
	}

	if(!sgm4154x_dpdm_detect_is_done(sgm)) {
		dev_err(sgm->dev, "DPDM detecte not done, disable charge\n");
		goto err;
	}
#if defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)
	switch(sgm->state.chrg_type) {
		case SGM4154x_USB_SDP:
			S_SGM_LOGE("SGM4154x slave charger type: SDP\n");
			curr_in_limit = 500000;
			break;

		case SGM4154x_USB_CDP:
			S_SGM_LOGE("SGM4154x slave charger type: CDP\n");
			curr_in_limit = 1500000;
			break;

		case SGM4154x_USB_DCP:
			S_SGM_LOGE("SGM4154x slave charger type: DCP\n");
			curr_in_limit = 2400000;
			break;

		case SGM4154x_UNKNOWN:
			S_SGM_LOGE("SGM4154x slave charger type: UNKNOWN\n");
			curr_in_limit = 500000;
			break;
		case SGM4154x_NON_STANDARD:
			S_SGM_LOGE("SGM4154x slave charger type: NON_STANDARD\n");
			curr_in_limit = 1000000;
			break;

		case SGM4154x_OTG_MODE:
			S_SGM_LOGE("SGM4154x OTG mode do nothing\n");
			goto err;

		default:
			S_SGM_LOGE("SGM4154x slave charger type: default\n");
			//curr_in_limit = 500000;
			//break;
			return;
	}

	//set charge parameters
	S_SGM_LOGE("Update: curr_in_limit = %d\n", curr_in_limit);
	sgm4154x_set_input_curr_lim(sgm, curr_in_limit);
#endif
	//enable charge
	sgm4154x_enable_charger(sgm);

	// sgm4154x_slave_dump_register(sgm);
	power_supply_changed(sgm->charger);
//	power_supply_changed(sgm->ac);	
	return;
err:
	//release wakelock
	power_supply_changed(sgm->charger);
//	power_supply_changed(sgm->ac);	
	S_SGM_LOGE("Relax wakelock\n");
	__pm_relax(sgm->charger_wakelock);
	return;
}

static irqreturn_t sgm4154x_slave_irq_handler_thread(int irq, void *private)
{
	struct sgm4154x_device *sgm = private;

	//lock wakelock
	S_SGM_LOGE("entry\n");
    #if defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__) 
	schedule_delayed_work(&sgm->charge_detect_delayed_work, 100);
	//power_supply_changed(sgm->charger);
	#endif
	return IRQ_HANDLED;
}
#endif

static enum power_supply_property sgm4154x_power_supply_props[] = {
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
	//POWER_SUPPLY_PROP_CHARGING_ENABLED,
	POWER_SUPPLY_PROP_PRESENT
};

static char *sgm4154x_charger_supplied_to[] = {
	"battery",	
};

static struct power_supply_desc sgm4154x_power_supply_desc = {
	.name = "minor-charger",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.usb_types = sgm4154x_slave_usb_type,
	.num_usb_types = ARRAY_SIZE(sgm4154x_slave_usb_type),
	.properties = sgm4154x_power_supply_props,
	.num_properties = ARRAY_SIZE(sgm4154x_power_supply_props),
	.get_property = sgm4154x_slave_charger_get_property,
	.set_property = sgm4154x_slave_charger_set_property,
	.property_is_writeable = sgm4154x_slave_property_is_writeable,
};


static bool sgm4154x_slave_is_volatile_reg(struct device *dev, unsigned int reg)
{
	switch (reg) {	
	case SGM4154x_CHRG_CTRL_0...SGM4154x_CHRG_CTRL_f:	
		return true;
	default:
		return false;
	}
}

static const struct regmap_config sgm4154x_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,

	.max_register = SGM4154x_CHRG_CTRL_f,
	.reg_defaults	= sgm4154x_reg_defs,
	.num_reg_defaults = ARRAY_SIZE(sgm4154x_reg_defs),
	.cache_type = REGCACHE_RBTREE,
	
	.volatile_reg = sgm4154x_slave_is_volatile_reg,
};

static int sgm4154x_power_supply_init(struct sgm4154x_device *sgm,
							struct device *dev)
{
	struct power_supply_config psy_cfg = { .drv_data = &sgm_charger_info_driver,
						.of_node = dev->of_node, };

	psy_cfg.supplied_to = sgm4154x_charger_supplied_to;
	psy_cfg.num_supplicants = ARRAY_SIZE(sgm4154x_charger_supplied_to);

	sgm->charger = devm_power_supply_register(sgm->dev,
						 &sgm4154x_power_supply_desc,
						 &psy_cfg);
	if (IS_ERR(sgm->charger))
		return -EINVAL;

	return 0;
}

static int sgm4154x_hw_init(struct sgm4154x_device *sgm)
{
	int ret = 0;
	struct power_supply_battery_info bat_info = { };
	int i = 0;

	regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_b, REG_RST, REG_RST);
	sgm4154x_set_wdt_rst(sgm,true);

	do {
		ret = sgm4154x_set_watchdog_timer(sgm,WATCHDOG_DISABLE);  //disable WTDOS
		if (ret) {
			dev_notice(sgm->dev,"[%s]sgm4154x_set_watchdog_timer failed,ret :%d\r\n",__func__,ret);
		}
		i++;
	} while(ret && (i <= 3));

	regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_a, IINDPM_INT_MASK, IINDPM_INT_MASK);//disable IINDPM_INT_MASK
	regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_a, VINDPM_INT_MASK, VINDPM_INT_MASK);//disable VINDPM_INT_MASK

	bat_info.constant_charge_current_max_ua =
			SGM4154x_ICHRG_I_DEF_uA;

	bat_info.constant_charge_voltage_max_uv =
			SGM4154x_VREG_V_DEF_uV;

	bat_info.precharge_current_ua =
			SGM4154x_PRECHRG_I_DEF_uA;

	bat_info.charge_term_current_ua =
			SGM4154x_TERMCHRG_I_DEF_uA;

	sgm->init_data.max_ichg =
			SGM4154x_ICHRG_I_MAX_uA;

	sgm->init_data.max_vreg =
			SGM4154x_VREG_V_MAX_uV;

	ret = sgm4154x_set_ichrg_curr(sgm,
				bat_info.constant_charge_current_max_ua);
	if (ret)
		goto err_out;

	ret = sgm4154x_set_prechrg_curr(sgm, bat_info.precharge_current_ua);
	if (ret)
		goto err_out;

	/*set cv is 4450mv begin*/
	ret = sgm4154x_set_chrg_volt(sgm,
				bat_info.constant_charge_voltage_max_uv);
	if (ret)
		goto err_out;

	ret = sgm4154x_vreg_fine_tuning(sgm,VREG_FT_DN_16mV);
	if (ret)
		goto err_out;
	/*set cv is 4450mv end*/

	ret = sgm4154x_set_term_curr(sgm, bat_info.charge_term_current_ua);
	if (ret)
		goto err_out;

	/*ret = sgm4154x_set_input_volt_lim(sgm, sgm->init_data.vlim);
	if (ret)
		goto err_out;*/

	ret = sgm4154x_set_input_curr_lim(sgm, sgm->init_data.ilim);
	if (ret)
		goto err_out;

	ret = sgm4154x_set_vac_ovp(sgm);//14V
	if (ret)
		goto err_out;	

	ret = sgm4154x_set_recharge_volt(sgm, 100);//100~200mv

	if (ret)
		goto err_out;
#ifdef SGM4154X_SLAVE_CUSTOM
	ret = sgm4154x_disable_charger(sgm);
	if (ret)
		goto err_out;

	ret = sgm4154x_set_hiz_en(sgm,true);
	if (ret)
		goto err_out;
#endif
	
	dev_notice(sgm->dev, "ichrg_curr:%d prechrg_curr:%d chrg_vol:%d"
		" term_curr:%d input_curr_lim:%d ",
		bat_info.constant_charge_current_max_ua,
		bat_info.precharge_current_ua,
		bat_info.constant_charge_voltage_max_uv,
		bat_info.charge_term_current_ua,
		sgm->init_data.ilim);

	return 0;

err_out:
	return ret;
}

static int sgm4154x_parse_dt(struct sgm4154x_device *sgm)
{
	int ret;
	u32 val = 0;
#ifdef SGM4154X_SLAVE_IRQ_ENABLED
	int irq_gpio = 0, irqn = 0;
#endif
	//int chg_en_gpio = 0;
	#if 0
	ret = device_property_read_u32(sgm->dev, "watchdog-timer",
				       &sgm->watchdog_timer);
	if (ret)
		sgm->watchdog_timer = SGM4154x_WATCHDOG_DIS;

	if (sgm->watchdog_timer > SGM4154x_WATCHDOG_MAX ||
	    sgm->watchdog_timer < SGM4154x_WATCHDOG_DIS)
		return -EINVAL;
	#endif
	ret = device_property_read_u32(sgm->dev,
				       "input-voltage-limit-microvolt",
				       &sgm->init_data.vlim);
	if (ret)
		sgm->init_data.vlim = SGM4154x_VINDPM_DEF_uV;

	if (sgm->init_data.vlim > SGM4154x_VINDPM_V_MAX_uV ||
	    sgm->init_data.vlim < SGM4154x_VINDPM_V_MIN_uV)
		return -EINVAL;

	ret = device_property_read_u32(sgm->dev,
				       "input-current-limit-microamp",
				       &sgm->init_data.ilim);
	if (ret)
		sgm->init_data.ilim = SGM4154x_IINDPM_DEF_uA;

	if (sgm->init_data.ilim > SGM4154x_IINDPM_I_MAX_uA ||
	    sgm->init_data.ilim < SGM4154x_IINDPM_I_MIN_uA)
		return -EINVAL;

#ifdef SGM4154X_SLAVE_IRQ_ENABLED
	irq_gpio = of_get_named_gpio(sgm->dev->of_node, "sgm,irq-gpio", 0);
	if (!gpio_is_valid(irq_gpio))
	{
		dev_err(sgm->dev, "%s: %d gpio get failed\n", __func__, irq_gpio);
		return -EINVAL;
	}
	ret = gpio_request(irq_gpio, "sgm4154x irq pin");
	if (ret) {
		dev_err(sgm->dev, "%s: %d gpio request failed\n", __func__, irq_gpio);
		return ret;
	}
	gpio_direction_input(irq_gpio);
	irqn = gpio_to_irq(irq_gpio);
	if (irqn < 0) {
		dev_err(sgm->dev, "%s:%d gpio_to_irq failed\n", __func__, irqn);
		return irqn;
	}
	sgm->client->irq = irqn;
#endif
	/*
	chg_en_gpio = of_get_named_gpio(sgm->dev->of_node, "sgm,chg-en-gpio", 0);
	if (!gpio_is_valid(chg_en_gpio))
	{
		dev_err(sgm->dev, "%s: %d gpio get failed\n", __func__, chg_en_gpio);
		return -EINVAL;
	}
	ret = gpio_request(chg_en_gpio, "sgm chg en pin");
	if (ret) {
		dev_err(sgm->dev, "%s: %d gpio request failed\n", __func__, chg_en_gpio);
		return ret;
	}
	gpio_direction_output(chg_en_gpio,0);//default enable charge
	*/
	/* sw jeita */
	sgm->enable_sw_jeita = of_property_read_bool(sgm->dev->of_node, "enable_sw_jeita");

	if (of_property_read_u32(sgm->dev->of_node, "jeita_temp_above_t4_cv", &val) >= 0)
		sgm->data.jeita_temp_above_t4_cv = val;
	else {
		dev_err(sgm->dev, "use default JEITA_TEMP_ABOVE_T4_CV:%d\n",JEITA_TEMP_ABOVE_T4_CV);
		sgm->data.jeita_temp_above_t4_cv = JEITA_TEMP_ABOVE_T4_CV;
	}

	if (of_property_read_u32(sgm->dev->of_node, "jeita_temp_t3_to_t4_cv", &val) >= 0)
		sgm->data.jeita_temp_t3_to_t4_cv = val;
	else {
		dev_err(sgm->dev, "use default JEITA_TEMP_T3_TO_T4_CV:%d\n",JEITA_TEMP_T3_TO_T4_CV);
		sgm->data.jeita_temp_t3_to_t4_cv = JEITA_TEMP_T3_TO_T4_CV;
	}

	if (of_property_read_u32(sgm->dev->of_node, "jeita_temp_t2_to_t3_cv", &val) >= 0)
		sgm->data.jeita_temp_t2_to_t3_cv = val;
	else {
		dev_err(sgm->dev, "use default JEITA_TEMP_T2_TO_T3_CV:%d\n",JEITA_TEMP_T2_TO_T3_CV);
		sgm->data.jeita_temp_t2_to_t3_cv = JEITA_TEMP_T2_TO_T3_CV;
	}

	if (of_property_read_u32(sgm->dev->of_node, "jeita_temp_t1_to_t2_cv", &val) >= 0)
		sgm->data.jeita_temp_t1_to_t2_cv = val;
	else {
		dev_err(sgm->dev, "use default JEITA_TEMP_T1_TO_T2_CV:%d\n",JEITA_TEMP_T1_TO_T2_CV);
		sgm->data.jeita_temp_t1_to_t2_cv = JEITA_TEMP_T1_TO_T2_CV;
	}

	if (of_property_read_u32(sgm->dev->of_node, "jeita_temp_t0_to_t1_cv", &val) >= 0)
		sgm->data.jeita_temp_t0_to_t1_cv = val;
	else {
		dev_err(sgm->dev, "use default JEITA_TEMP_T0_TO_T1_CV:%d\n",JEITA_TEMP_T0_TO_T1_CV);
		sgm->data.jeita_temp_t0_to_t1_cv = JEITA_TEMP_T0_TO_T1_CV;
	}

	if (of_property_read_u32(sgm->dev->of_node, "jeita_temp_below_t0_cv", &val) >= 0)
		sgm->data.jeita_temp_below_t0_cv = val;
	else {
		dev_err(sgm->dev, "use default JEITA_TEMP_BELOW_T0_CV:%d\n",JEITA_TEMP_BELOW_T0_CV);
		sgm->data.jeita_temp_below_t0_cv = JEITA_TEMP_BELOW_T0_CV;
	}
	S_SGM_LOGE("enable_sw_jeita = %d,CV1 = %d,CV2 = %d,CV3 = %d,CV4 = %d,CV5 = %d,CV6 = %d\n",
			sgm->enable_sw_jeita,sgm->data.jeita_temp_above_t4_cv,sgm->data.jeita_temp_t3_to_t4_cv,
			sgm->data.jeita_temp_t2_to_t3_cv,sgm->data.jeita_temp_t1_to_t2_cv,
			sgm->data.jeita_temp_t0_to_t1_cv,sgm->data.jeita_temp_below_t0_cv);

	if (of_property_read_u32(sgm->dev->of_node, "jeita_temp_above_t4_cc_current", &val) >= 0)
		sgm->data.jeita_temp_above_t4_cc_current = val;

	if (of_property_read_u32(sgm->dev->of_node, "jeita_temp_t3_to_t4_cc_current", &val) >= 0)
		sgm->data.jeita_temp_t3_to_t4_cc_current = val;
	else
		sgm->data.jeita_temp_t3_to_t4_cc_current = JEITA_TEMP_T3_TO_T4_CC_CURRENT;

	if (of_property_read_u32(sgm->dev->of_node, "jeita_temp_t2_to_t3_cc_current", &val) >= 0)
		sgm->data.jeita_temp_t2_to_t3_cc_current = val;
	else
		sgm->data.jeita_temp_t2_to_t3_cc_current = JEITA_TEMP_T2_TO_T3_CC_CURRENT;

	if (of_property_read_u32(sgm->dev->of_node, "jeita_temp_t1_to_t2_cc_current", &val) >= 0)
		sgm->data.jeita_temp_t1_to_t2_cc_current = val;
	else
		sgm->data.jeita_temp_t1_to_t2_cc_current = JEITA_TEMP_T1_TO_T2_CC_CURRENT;

	if (of_property_read_u32(sgm->dev->of_node, "jeita_temp_below_t0_cc_current", &val) >= 0)
		sgm->data.jeita_temp_below_t0_cc_current = val;
	else
		sgm->data.jeita_temp_below_t0_cc_current = JEITA_TEMP_BELOW_T0_CC_CURRENT;

	S_SGM_LOGE("CC1 = %d,CC2 = %d,CC3 = %d,CC4 = %d,CC5 = %d\n",
			sgm->data.jeita_temp_above_t4_cc_current,sgm->data.jeita_temp_t3_to_t4_cc_current,
			sgm->data.jeita_temp_t2_to_t3_cc_current,sgm->data.jeita_temp_t1_to_t2_cc_current,
			sgm->data.jeita_temp_below_t0_cc_current);

	if (of_property_read_u32(sgm->dev->of_node, "temp_t4_thres", &val) >= 0)
		sgm->data.temp_t4_thres = val;
	else {
		dev_err(sgm->dev, "use default TEMP_T4_THRES:%d\n",TEMP_T4_THRES);
		sgm->data.temp_t4_thres = TEMP_T4_THRES;
	}
	if (of_property_read_u32(sgm->dev->of_node, "temp_t4_thres_minus_x_degree", &val) >= 0)
		sgm->data.temp_t4_thres_minus_x_degree = val;
	else {
		dev_err(sgm->dev,"use default TEMP_T4_THRES_MINUS_X_DEGREE:%d\n",TEMP_T4_THRES_MINUS_X_DEGREE);
		sgm->data.temp_t4_thres_minus_x_degree = TEMP_T4_THRES_MINUS_X_DEGREE;
	}

	if (of_property_read_u32(sgm->dev->of_node, "temp_t3_thres", &val) >= 0)
		sgm->data.temp_t3_thres = val;
	else {
		dev_err(sgm->dev,"use default TEMP_T3_THRES:%d\n",TEMP_T3_THRES);
		sgm->data.temp_t3_thres = TEMP_T3_THRES;
	}

	if (of_property_read_u32(sgm->dev->of_node, "temp_t3_thres_minus_x_degree", &val) >= 0)
		sgm->data.temp_t3_thres_minus_x_degree = val;
	else {
		dev_err(sgm->dev,"use default TEMP_T3_THRES_MINUS_X_DEGREE:%d\n",TEMP_T3_THRES_MINUS_X_DEGREE);
		sgm->data.temp_t3_thres_minus_x_degree = TEMP_T3_THRES_MINUS_X_DEGREE;
	}

	if (of_property_read_u32(sgm->dev->of_node, "temp_t2_thres", &val) >= 0)
		sgm->data.temp_t2_thres = val;
	else {
		dev_err(sgm->dev,"use default TEMP_T2_THRES:%d\n",TEMP_T2_THRES);
		sgm->data.temp_t2_thres = TEMP_T2_THRES;
	}

	if (of_property_read_u32(sgm->dev->of_node, "temp_t2_thres_plus_x_degree", &val) >= 0)
		sgm->data.temp_t2_thres_plus_x_degree = val;
	else {
		dev_err(sgm->dev,"use default TEMP_T2_THRES_PLUS_X_DEGREE:%d\n",TEMP_T2_THRES_PLUS_X_DEGREE);
		sgm->data.temp_t2_thres_plus_x_degree = TEMP_T2_THRES_PLUS_X_DEGREE;
	}

	if (of_property_read_u32(sgm->dev->of_node, "temp_t1_thres", &val) >= 0)
		sgm->data.temp_t1_thres = val;
	else {
		dev_err(sgm->dev,"use default TEMP_T1_THRES:%d\n",TEMP_T1_THRES);
		sgm->data.temp_t1_thres = TEMP_T1_THRES;
	}

	if (of_property_read_u32(sgm->dev->of_node, "temp_t1_thres_plus_x_degree", &val) >= 0)
		sgm->data.temp_t1_thres_plus_x_degree = val;
	else {
		dev_err(sgm->dev,"use default TEMP_T1_THRES_PLUS_X_DEGREE:%d\n",TEMP_T1_THRES_PLUS_X_DEGREE);
		sgm->data.temp_t1_thres_plus_x_degree = TEMP_T1_THRES_PLUS_X_DEGREE;
	}

	if (of_property_read_u32(sgm->dev->of_node, "temp_t0_thres", &val) >= 0)
		sgm->data.temp_t0_thres = val;
	else {
		dev_err(sgm->dev,"use default TEMP_T0_THRES:%d\n",TEMP_T0_THRES);
		sgm->data.temp_t0_thres = TEMP_T0_THRES;
	}

	if (of_property_read_u32(sgm->dev->of_node, "temp_t0_thres_plus_x_degree", &val) >= 0)
		sgm->data.temp_t0_thres_plus_x_degree = val;
	else {
		dev_err(sgm->dev,"use default TEMP_T0_THRES_PLUS_X_DEGREE:%d\n",TEMP_T0_THRES_PLUS_X_DEGREE);
		sgm->data.temp_t0_thres_plus_x_degree = TEMP_T0_THRES_PLUS_X_DEGREE;
	}

	if (of_property_read_u32(sgm->dev->of_node, "temp_neg_10_thres", &val) >= 0)
		sgm->data.temp_neg_10_thres = val;
	else {
		dev_err(sgm->dev,"use default TEMP_NEG_10_THRES:%d\n",TEMP_NEG_10_THRES);
		sgm->data.temp_neg_10_thres = TEMP_NEG_10_THRES;
	}
	S_SGM_LOGE("thres4 = %d,thres3 = %d,thres2 = %d,thres1 = %d,thres0 = %d\n",
			sgm->data.temp_t4_thres,sgm->data.temp_t3_thres,
			sgm->data.temp_t2_thres,sgm->data.temp_t1_thres,
			sgm->data.temp_t0_thres);
	return 0;
}

static int sgm4154x_set_otg_voltage(struct sgm4154x_device *sgm, int uv)
{
	int ret = 0;
	int reg_val = -1;
	int i = 0;
	while(i<4){
		if (uv == BOOST_VOLT_LIMIT[i]){
			reg_val = i;
			break;
		}
		i++;
	}
	if (reg_val < 0)
		return reg_val;
	reg_val = reg_val << 4;
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_6,
				  SGM4154x_BOOSTV, reg_val);

	return ret;
}

static int sgm4154x_set_otg_current(struct sgm4154x_device *sgm, int ua)
{
	int ret = 0;	
	
	if (ua == BOOST_CURRENT_LIMIT[0]){
		ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_2, SGM4154x_BOOST_LIM,
                     0); 
	}
		
	else if (ua == BOOST_CURRENT_LIMIT[1]){
		ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_2, SGM4154x_BOOST_LIM,
                     BIT(7)); 
	}
	return ret;
}

static int sgm4154x_slave_enable_vbus(struct regulator_dev *rdev)
{
	struct sgm4154x_device *sgm = rdev_get_drvdata(rdev);	
	int ret = 0;
	
	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_1, SGM4154x_OTG_EN,
                     SGM4154x_OTG_EN);
	return ret;
}

static int sgm4154x_slave_slave_enable_vbus(struct regulator_dev *rdev)
{
	struct sgm4154x_device *sgm = rdev_get_drvdata(rdev);	
	int ret = 0;

	ret = regmap_update_bits(sgm->regmap, SGM4154x_CHRG_CTRL_1, SGM4154x_OTG_EN,
                     0);

	return ret;
}

static int sgm4154x_slave_is_enabled_vbus(struct regulator_dev *rdev)
{
	struct sgm4154x_device *sgm = rdev_get_drvdata(rdev);
	int temp = 0;
	int ret = 0;

	ret = regmap_read(sgm->regmap, SGM4154x_CHRG_CTRL_1, &temp);
	return (temp&SGM4154x_OTG_EN)? 1 : 0;
}

static struct regulator_ops sgm4154x_vbus_ops = {
	.enable = sgm4154x_slave_enable_vbus,
	.disable = sgm4154x_slave_slave_enable_vbus,
	.is_enabled = sgm4154x_slave_is_enabled_vbus,
};

static struct regulator_desc sgm4154x_otg_rdesc = {
	.of_match = "slave-usb-otg-vbus",
	.name = "slave-usb-otg-vbus",
	.ops = &sgm4154x_vbus_ops,
	.owner = THIS_MODULE,
	.type = REGULATOR_VOLTAGE,
	.fixed_uV = 5000000,
	.n_voltages = 1,
};

static int sgm4154x_vbus_regulator_register(struct sgm4154x_device *sgm)
{
	struct regulator_config config = {};
	int ret = 0;
	/* otg regulator */
	config.dev = sgm->dev;
	config.driver_data = sgm;
	sgm->otg_rdev = devm_regulator_register(sgm->dev,
						&sgm4154x_otg_rdesc, &config);
	sgm->otg_rdev->constraints->valid_ops_mask |= REGULATOR_CHANGE_STATUS;
	if (IS_ERR(sgm->otg_rdev)) {
		ret = PTR_ERR(sgm->otg_rdev);
		pr_info("%s: register otg regulator failed (%d)\n", __func__, ret);
	}
	return ret;
}

#if 0
static int sgm4154x_slave_suspend_notifier(struct notifier_block *nb,
                unsigned long event,
                void *dummy)
{
    struct sgm4154x_device *sgm = container_of(nb, struct sgm4154x_device, pm_nb);

    switch (event) {

    case PM_SUSPEND_PREPARE:
        S_SGM_LOGE("sgm4154x PM_SUSPEND \n");

        cancel_delayed_work_sync(&sgm->charge_monitor_work);

        sgm->sgm4154x_suspend_flag = 1;

        return NOTIFY_OK;

    case PM_POST_SUSPEND:
        S_SGM_LOGE("sgm4154x PM_RESUME \n");

        schedule_delayed_work(&sgm->charge_monitor_work, 0);

        sgm->sgm4154x_suspend_flag = 0;

        return NOTIFY_OK;

    default:
        return NOTIFY_DONE;
    }
}
#endif

static int sgm4154x_hw_chipid_detect(struct sgm4154x_device *sgm)
{
	int ret = 0;
	int val = 0;

	ret = regmap_read(sgm->regmap,SGM4154x_CHRG_CTRL_b,&val);
	if (ret < 0)
	{
		pr_info("[%s] read SGM4154x_CHRG_CTRL_b fail\n", __func__);
		return ret;
	}

	pr_info("[%s] Reg[0x0B]=0x%x\n", __func__,val);

	return val;
}

static int SGM41543D_i2c_init(struct i2c_client *client,struct sgm4154x_device *sgm)
{
	int ret;

	client->addr = 0x0B;

	sgm->regmap = devm_regmap_init_i2c(client, &sgm4154x_regmap_config);
	if (IS_ERR(sgm->regmap)) {
		dev_err(&client->dev, "Failed to allocate register map\n");
		return PTR_ERR(sgm->regmap);
	}

	i2c_set_clientdata(client, sgm);
	ret = sgm4154x_hw_chipid_detect(sgm);

	return ret;
}


static int sgm4154x_slave_probe(struct i2c_client *client,
			 const struct i2c_device_id *id)
{
	struct device *dev = &client->dev;
	struct sgm4154x_device *sgm;
	int ret;
#ifndef SLAVE_CHARGE
	int otg_notify;
#endif
	char *name = NULL;
	
	sgm = devm_kzalloc(dev, sizeof(*sgm), GFP_KERNEL);
	if (!sgm)
		return -ENOMEM;

	sgm->client = client;
	sgm->dev = dev;

	static_sgm = sgm;

	mutex_init(&sgm->lock);

	strncpy(sgm->model_name, id->name, I2C_NAME_SIZE);

	sgm->regmap = devm_regmap_init_i2c(client, &sgm4154x_regmap_config);
	if (IS_ERR(sgm->regmap)) {
		dev_err(dev, "Failed to allocate register map\n");
		return PTR_ERR(sgm->regmap);
	}

	i2c_set_clientdata(client, sgm);

	ret = sgm4154x_hw_chipid_detect(sgm);
	if ((ret & SGM4154x_PN_MASK) != SGM4154x_PN_41542_ID){
		ret = SGM41543D_i2c_init(client, sgm);
		if((ret & SGM4154x_PN_MASK) != SGM4154x_PN_41543D_ID){
			pr_info("[%s] device not found !!!\n", __func__);
			return ret;
		}
	}


	// Customer customization
	ret = sgm4154x_parse_dt(sgm);
	if (ret) {
		dev_err(dev, "Failed to read device tree properties%d\n", ret);
		return ret;
	}

	name = devm_kasprintf(sgm->dev, GFP_KERNEL, "%s",
		"sgm4154x suspend wakelock");
	sgm->charger_wakelock =
		wakeup_source_register(NULL, name);

#ifndef SLAVE_CHARGE
	/* OTG reporting */
	sgm->usb2_phy = devm_usb_get_phy(dev, USB_PHY_TYPE_USB2);
	if (!IS_ERR_OR_NULL(sgm->usb2_phy)) {
		INIT_WORK(&sgm->usb_work, sgm4154x_slave_usb_work);
		sgm->usb_nb.notifier_call = sgm4154x_slave_usb_notifier;
		otg_notify = usb_register_notifier(sgm->usb2_phy, &sgm->usb_nb);
	}

	sgm->usb3_phy = devm_usb_get_phy(dev, USB_PHY_TYPE_USB3);
	if (!IS_ERR_OR_NULL(sgm->usb3_phy)) {
		INIT_WORK(&sgm->usb_work, sgm4154x_slave_usb_work);
		sgm->usb_nb.notifier_call = sgm4154x_slave_usb_notifier;
		otg_notify = usb_register_notifier(sgm->usb3_phy, &sgm->usb_nb);
	}

	if (client->irq) {
		ret = devm_request_threaded_irq(dev, client->irq, NULL,
						sgm4154x_slave_irq_handler_thread,
						IRQF_TRIGGER_FALLING |
						IRQF_ONESHOT,
						dev_name(&client->dev), sgm);
		if (ret)
			goto error_out;
		enable_irq_wake(client->irq);
	}

	INIT_DELAYED_WORK(&sgm->charge_detect_delayed_work, charger_slave_detect_work_func);
#endif

#ifdef SGM4154X_SLAVE_IRQ_ENABLED
	INIT_DELAYED_WORK(&sgm->charge_monitor_work, charger_slave_monitor_work_func);
#endif

#if 0
	sgm->pm_nb.notifier_call = sgm4154x_slave_suspend_notifier;
    register_pm_notifier(&sgm->pm_nb);
#endif

	ret = sgm4154x_power_supply_init(sgm, dev);
	if (ret) {
		S_SGM_LOGE("Failed to register power supply\n");
		goto error_out;
	}

	ret = sgm4154x_hw_init(sgm);
	if (ret) {
		S_SGM_LOGE("Cannot initialize the chip.\n");
		goto error_out;
	}

	//OTG setting
	sgm4154x_set_otg_voltage(sgm, 5000000); //5V
	sgm4154x_set_otg_current(sgm, 1200000); //1.2A

	ret = sgm4154x_vbus_regulator_register(sgm);

#ifdef SGM4154X_SLAVE_IRQ_ENABLED
	schedule_delayed_work(&sgm->charge_monitor_work,100);
#endif

	S_SGM_LOGE("running success...\n");

	return ret;

error_out:
	if (!IS_ERR_OR_NULL(sgm->usb2_phy))
		usb_unregister_notifier(sgm->usb2_phy, &sgm->usb_nb);

	if (!IS_ERR_OR_NULL(sgm->usb3_phy))
		usb_unregister_notifier(sgm->usb3_phy, &sgm->usb_nb);
	return ret;
}

static int sgm4154x_slave_charger_remove(struct i2c_client *client)
{
    struct sgm4154x_device *sgm = i2c_get_clientdata(client);
	if(IS_ERR(sgm)){
		goto err;
	}

#ifdef SGM4154X_SLAVE_IRQ_ENABLED
	if(sgm->charge_monitor_work.work.func)
    	cancel_delayed_work_sync(&sgm->charge_monitor_work);
#endif

	if(!IS_ERR_OR_NULL(sgm->otg_rdev)){
    	regulator_unregister(sgm->otg_rdev);
		sgm->otg_rdev = NULL;
	}


	if(!IS_ERR_OR_NULL(sgm->charger)){
    	power_supply_unregister(sgm->charger);
		sgm->charger = NULL;
	}

	mutex_destroy(&sgm->lock);

err:
    return 0;
}

static void sgm4154x_slave_charger_shutdown(struct i2c_client *client)
{
    int ret = 0;

	struct sgm4154x_device *sgm = i2c_get_clientdata(client);
    ret = sgm4154x_disable_charger(sgm);
    if (ret) {
        S_SGM_LOGE("Failed to disable charger, ret = %d\n", ret);
    }
    pr_info("sgm4154x_slave_charger_shutdown\n");
}

static const struct i2c_device_id sgm4154x_slave_i2c_ids[] = {
	{ "sgm41541s", 0 },
	{ "sgm41542s", 0 },
	{ "sgm41516", 0 },
	{ "sgm41516D", 0 },
	{},
};
MODULE_DEVICE_TABLE(i2c, sgm4154x_slave_i2c_ids);

static const struct of_device_id sgm4154x_slave_of_match[] = {
	{ .compatible = "sgm,sgm41541s", },
	{ .compatible = "sgm,sgm41542s", },
	{ .compatible = "sgm,sgm41516", },
	{ .compatible = "sgm,sgm41516D", },
	{ },
};
MODULE_DEVICE_TABLE(of, sgm4154x_slave_of_match);

static struct i2c_driver sgm4154x_slave_driver = {
	.driver = {
		.name = "sgm4154x-slave-charger",
		.of_match_table = sgm4154x_slave_of_match,		
	},
	.probe = sgm4154x_slave_probe,
	.remove = sgm4154x_slave_charger_remove,
	.shutdown = sgm4154x_slave_charger_shutdown,
	.id_table = sgm4154x_slave_i2c_ids,
};

module_i2c_driver(sgm4154x_slave_driver);
MODULE_AUTHOR(" qhq <Allen_qin@sg-micro.com>");
MODULE_DESCRIPTION("sgm4154x slave charger driver");
MODULE_LICENSE("GPL v2");

