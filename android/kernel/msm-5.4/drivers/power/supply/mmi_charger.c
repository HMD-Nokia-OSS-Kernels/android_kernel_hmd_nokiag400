/*
 * Copyright (C) 2020 Richtek Inc.
 *
 * Richtek RT PD Manager
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */
#include <linux/init.h>
#include <linux/extcon-provider.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/usb/typec.h>
#include <linux/version.h>
#include <linux/of_gpio.h>
#include <linux/gpio.h>
#include <linux/regulator/consumer.h>
#include <linux/of_platform.h>
#include <linux/workqueue.h>
#include <linux/iio/consumer.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/suspend.h>
#include <linux/of_irq.h>
#include <linux/pm_wakeup.h>
#include <linux/interrupt.h>
#include <linux/spinlock.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/alarmtimer.h>
#include <linux/power_supply.h>
#include "mmi_charger.h"
#include "debug_log.h"

#include <linux/reboot.h>

#define MMI_ENABLE_LOG 1
#define MMI_DEBUG(fmt, arg...)													\
{																				\
    if (MMI_ENABLE_LOG)															\
        printk("[mmi-charge][%s:%d]" fmt, __FUNCTION__ ,__LINE__,##arg);		\
    else {}																		\
}

static bool bc12_rerun_status = true;

static int max_batt_charge_soc = 100;

#ifdef HQ_NON_GKI
RAW_NOTIFIER_HEAD(usb_insert_notifier);
int call_sar_notifiers(unsigned long val, void *v)
{
    return raw_notifier_call_chain(&usb_insert_notifier, val, v);
}
EXPORT_SYMBOL(call_sar_notifiers);
int register_sar_notifier(struct notifier_block *nb)
{
    int err = 0;
    err = raw_notifier_chain_register(&usb_insert_notifier, nb);  

    if (err) {
        goto out;
    }

out:
    return err;
}
EXPORT_SYMBOL(register_sar_notifier);
#endif


static bool is_demo_mode = true;
#define DEMO_MODE_WORK_RECHECK_DELAY_1S 1000	/* 1 sec */



static hvdcp_enable_status = false;

static bool is_evt_board_id = false;

static bool usb_state = false;

int charger_load_status;
EXPORT_SYMBOL(charger_load_status);
int battery_load_status;
EXPORT_SYMBOL(battery_load_status);

int g_check_qc_count = 0;

static struct mmi_charger *static_mmi_chg;
struct charging_info_ops *master_charger_ops;
struct charging_info_ops *slave_charger_ops;
struct battery_info_ops *fg_ops;
static struct power_supply_desc mmi_charger_power_supply_desc;
static struct power_supply_desc mmi_charger_usb_psy_desc;
static struct battery_info_ops battery_info_drv_list[CHARGER_DRV_MAX_COUNT];
static struct charging_info_ops charging_info_drv_list[CHARGER_DRV_MAX_COUNT];

//int hq_set_prop_system_temp_level(struct mmi_charger *mmi_chg, u32 store_value);
int hq_set_prop_system_temp_level(struct mmi_charger *mmi_chg,  const union power_supply_propval *val);

static void mmi_charger_start_timer(struct mmi_charger *mmi_chg, unsigned long delay_to_start);
static void _wake_up_charger(struct mmi_charger *mmi_chg);


static int mmi_get_usb_vbus(unsigned int *usb_vbus);

static int check_qc_status(struct mmi_charger *mmi_chg);



#ifdef HQ_NON_GKI
static int is_poweroff_charging_mode(unsigned int *charging_off)
{
	char *ptr;
	//printk("=====================saved_command_line=(%s)\n", saved_command_line);
	ptr = strstr(saved_command_line, "androidboot.mode=charger");
	if (ptr != NULL)
	{
		printk("==========power_off_charge=======true====\r\n");
		*charging_off = 1;
	}else{
		printk("==========power_off_charge=====false======\r\n");
	*charging_off = 0;
	}

	return 0;
}
#endif


/*****************************************************************
            * MORE ADD CHARGER REGISTRATION *
 ****************************************************************/
enum {
	BATTERY_CHARGING_ENABLED = 0,
	CHARGE_CONTROL_LIMIT,
	CHARGE_CONTROL_LIMIT_MAX,
};
ssize_t mmi_chg_show_attrs(struct device *dev,
                                struct device_attribute *attr, char *buf);
ssize_t mmi_chg_store_attrs(struct device *dev,
                                struct device_attribute *attr, const char *buf, size_t count);
#define MMI_CHARGER_ATTR(_name)                              \
{                                                                           \
        .attr = {.name = #_name, .mode = 0644},     \
        .show = mmi_chg_show_attrs,                      \
        .store = mmi_chg_store_attrs,                        \
}

static struct device_attribute mmi_charger_attrs[] = {
	MMI_CHARGER_ATTR(charging_enabled),
	MMI_CHARGER_ATTR(charge_control_limit),
	MMI_CHARGER_ATTR(charge_control_limit_max),
};

ssize_t mmi_chg_show_attrs(struct device *dev, struct device_attribute *attr, char *buf)
{
	int i = 0;
	const ptrdiff_t offset = attr - mmi_charger_attrs;

	switch (offset) {
	case BATTERY_CHARGING_ENABLED:
        i += scnprintf(buf + i, PAGE_SIZE - i, "%d\n", mmi_charger_get_charging_enabled(master_charger_ops));
		break;
	case CHARGE_CONTROL_LIMIT:
		//ret = sgm4154x_get_prop_system_temp_level(sgm, val);
		i += scnprintf(buf + i, PAGE_SIZE - i, "%d\n", static_mmi_chg->system_temp_level);
		break;
	case CHARGE_CONTROL_LIMIT_MAX:
		//ret = sgm4154x_get_prop_system_temp_level_max(sgm, val);
		i += scnprintf(buf + i, PAGE_SIZE - i, "%d\n",  static_mmi_chg->thermal_levels);
		break;
	default:
		return -EINVAL;
	}
	return i;
}

ssize_t mmi_chg_store_attrs(struct device *dev, struct device_attribute *attr, const char *buf, size_t count)
{
	const ptrdiff_t offset = attr - mmi_charger_attrs;
	int ret = 0;
	u32 store_value;

	if (static_mmi_chg == NULL || buf == NULL || kstrtouint(buf, 10, &store_value)) {
		return -ENXIO;
	}

	MMI_DEBUG("store_value = %d \n", store_value);
	ret = count;

	switch (offset) {
	case BATTERY_CHARGING_ENABLED:
        pr_info("BATTERY_CHARGING_ENABLED is set [%d]\n", store_value);
        if (!store_value){
        	static_mmi_chg->charging_node_status = true;
        	mmi_discharger_and_notcharging(MASTER_CHARGER_CONTROL, false);

        	if(static_mmi_chg->is_pd_status){
				mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, false);
        	}

        }
        else if(store_value == 1){
        	static_mmi_chg->charging_node_status = false;
        	mmi_charger_set_disable_charger(master_charger_ops);
        	mmi_charger_set_disable_charger(slave_charger_ops);
        }
        else if(store_value == 2){
        	static_mmi_chg->charging_node_status = false;
        	mmi_charger_set_hiz_en(master_charger_ops,true);
        	mmi_charger_set_hiz_en(slave_charger_ops,true);
        }
		break;

	//case CHARGE_CONTROL_LIMIT:   //zxn
	//	hq_set_prop_system_temp_level(static_mmi_chg, store_value);
	//	break;

	default:
		ret = -EINVAL;
	}
	return ret;
}

static int mmi_chg_create_attrs(struct device *dev)
{
	unsigned long i;
	int rc;

	for (i = 0; i < ARRAY_SIZE(mmi_charger_attrs); i++) {
		rc = device_create_file(dev, &mmi_charger_attrs[i]);
		if (rc)
			goto create_attrs_failed;
	}
	return rc;

create_attrs_failed:
	MMI_DEBUG("failed (%d)\n", rc);
	while (i--)
		device_remove_file(dev, &mmi_charger_attrs[i]);
	return rc;
}

//int hq_set_prop_system_temp_level(struct mmi_charger *mmi_chg,
//				u32 store_value)
int hq_set_prop_system_temp_level(struct mmi_charger *mmi_chg,
				const union power_supply_propval *val)
{
	if (val->intval < 0)
		return -EINVAL;

	if (mmi_chg->thermal_levels <= 0)
		return -EINVAL;

	if (val->intval > mmi_chg->thermal_levels)
		return -EINVAL;

	mmi_chg->system_temp_level = val->intval;

	return 0;
}

/*****************************************************************
                    * CHARGER PSY REGISTRATION *
 ****************************************************************/
static int mmi_charger_charger_get_property(struct power_supply *psy,
				enum power_supply_property psp,
				union power_supply_propval *val)
{
    int ret = 0;
	struct mmi_charger *mmi_chg = power_supply_get_drvdata(psy);
	if(mmi_chg == NULL || master_charger_ops == NULL || slave_charger_ops == NULL)
	{
        MMI_DEBUG("NO CHARGE\n");
        return -ENODATA;
	}
	switch (psp) {
	case POWER_SUPPLY_PROP_CHARGE_TYPE:
        val->intval = mmi_charger_get_charger_type(master_charger_ops);
        break;
	case POWER_SUPPLY_PROP_HEALTH:
        val->intval = mmi_charger_get_health(master_charger_ops);
		break;
	case POWER_SUPPLY_PROP_ONLINE:
        val->intval = mmi_charger_get_online(master_charger_ops, NON_REAL_TIME);
		break;
	case POWER_SUPPLY_PROP_TYPE:
		val->intval = mmi_charger_get_type(master_charger_ops);
		break;
	case POWER_SUPPLY_PROP_USB_TYPE:
        val->intval = mmi_charger_get_usb_type(master_charger_ops);
		break;
	default:
		return -EINVAL;
	}

	return ret;
}
static int mmi_charger_charger_set_property(struct power_supply *psy,
		enum power_supply_property prop,
		const union power_supply_propval *val)
{
	int ret = -EINVAL;
	// struct mmi_charger *mmi_chg = power_supply_get_drvdata(psy);

	switch (prop) {
	default:
		return -EINVAL;
	}

	return ret;
}

static enum power_supply_property mmi_charger_power_supply_props[] = {
    POWER_SUPPLY_PROP_CHARGE_TYPE,
    POWER_SUPPLY_PROP_HEALTH,
    POWER_SUPPLY_PROP_ONLINE,
    POWER_SUPPLY_PROP_TYPE,
    POWER_SUPPLY_PROP_USB_TYPE,
};

static int mmi_charger_property_is_writeable(struct power_supply *psy,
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
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT:
		break;
	default:
		return -EINVAL;
	}
	return ret;
}

enum power_supply_usb_type mmi_charger_usb_type[] = {
	POWER_SUPPLY_USB_TYPE_UNKNOWN,
	POWER_SUPPLY_USB_TYPE_SDP,
	POWER_SUPPLY_USB_TYPE_DCP,
	POWER_SUPPLY_USB_TYPE_CDP,
};

static struct power_supply_desc mmi_charger_power_supply_desc = {
	.name = "mmi-charger",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.usb_types = mmi_charger_usb_type,
	.num_usb_types = ARRAY_SIZE(mmi_charger_usb_type),
	.properties = mmi_charger_power_supply_props,
	.num_properties = ARRAY_SIZE(mmi_charger_power_supply_props),
	.get_property = mmi_charger_charger_get_property,
	.set_property = mmi_charger_charger_set_property,
	.property_is_writeable = mmi_charger_property_is_writeable,
};

static int mmi_charger_power_supply_init(struct mmi_charger *mmi_chg,
							struct device *dev)
{
	struct power_supply_config psy_cfg = { .drv_data = mmi_chg,
						.of_node = dev->of_node, };

	mmi_chg->mmi_chg_psy = devm_power_supply_register(mmi_chg->dev,
						 &mmi_charger_power_supply_desc,
						 &psy_cfg);
	if (IS_ERR(mmi_chg->mmi_chg_psy))
		return -EINVAL;

	return 0;
}

/*****************************************************************
            * MORE ADD BATTERY REGISTRATION *
 ****************************************************************/
enum {
	RESISTANCE_ID = 0,
	BATTERY_TYPE,

	CHARGE_COUNTER,

};
ssize_t bat_show_attrs(struct device *dev,
                                struct device_attribute *attr, char *buf);

ssize_t bat_store_attrs(struct device *dev,
                                struct device_attribute *attr, const char *buf, size_t count);
#define BAT_ATTR(_name)                              \
{                                                                           \
        .attr = {.name = #_name, .mode = 0644},     \
        .show = bat_show_attrs,                      \
        .store = bat_store_attrs,                        \
}

static struct device_attribute bat_attrs[] = {
	BAT_ATTR(resistance_id),
	BAT_ATTR(battery_type),

	BAT_ATTR(charge_counter),

};

ssize_t bat_show_attrs(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct power_supply *psy = dev_get_drvdata(dev);
	struct cw_battery *cw_bat = power_supply_get_drvdata(psy);
	const ptrdiff_t offset = attr - bat_attrs;
	int i = 0;
	unsigned int value = 0;

	if (cw_bat == NULL) {
		pr_err("%s: charger is NULL \n", __func__);
		return -ENODEV;
	}

	switch (offset) {
	case RESISTANCE_ID:
		mmi_get_batt_id_ohm(&value);
		i += scnprintf(buf + i, PAGE_SIZE - i, "%d\n", value);
		pr_info("RESISTANCE_ID %s\n", buf);
		break;
	case BATTERY_TYPE:
		mmi_get_batt_id_ohm(&value);
		if(80000 < value < 110000)
		{
			i += scnprintf(buf, PAGE_SIZE, "%s\n", "HQ610_QN6170A_ALT_4900mAH_averaged");
			pr_err("BATTERY_TYPE %s i= %d\n", buf,i);
		}
		else if(20000 < value < 50000)
		{
			i += scnprintf(buf, PAGE_SIZE, "%s\n", "HQ610_QN6170A_FH_4900mAH_averaged");
			pr_err("BATTERY_TYPE %s i= %d\n", buf,i);
		}
		break;

	case CHARGE_COUNTER:
		i += scnprintf(buf + i, PAGE_SIZE - i, "%d\n", 18400);
		break;

	default:
		return -EINVAL;
		break;
	}
	return i;
}

ssize_t bat_store_attrs(struct device *dev, struct device_attribute *attr, const char *buf, size_t count)
{
	struct power_supply *psy = dev_get_drvdata(dev);
	struct mmi_charger *mmi_chg = power_supply_get_drvdata(psy);
	const ptrdiff_t offset = attr - bat_attrs;
	int ret = 0;
	u32 store_value;

	if (mmi_chg == NULL) {
		pr_err("%s: mmi_chg is NULL \n", __func__);
		return -ENODEV;
	}

	if (buf == NULL || kstrtouint(buf, 10, &store_value)) {
		return -ENXIO;
	}

	MMI_DEBUG("store_value = %d \n", __func__, store_value);
	ret = count;

	switch (offset) {
	case RESISTANCE_ID:
	case BATTERY_TYPE:
	default:
		ret = -EINVAL;
	}
	return ret;
}

static int mmi_bat_create_attrs(struct device *dev)
{
	unsigned long i;
	int rc;

	for (i = 0; i < ARRAY_SIZE(bat_attrs); i++) {
		rc = device_create_file(dev, &bat_attrs[i]);
		if (rc)
			goto create_attrs_failed;
	}
	return rc;

create_attrs_failed:
	pr_err("%s: failed (%d)\n", __func__, rc);
	while (i--)
		device_remove_file(dev, &bat_attrs[i]);
	return rc;
}

/*****************************************************************
                * BATTERY PSY REGISTRATION *
 ****************************************************************/
static int mmi_battery_set_property(struct power_supply *psy,
				enum power_supply_property psp,
				const union power_supply_propval *val)
{
	int ret = 0;
	struct mmi_charger *mmi_chg;
	mmi_chg = power_supply_get_drvdata(psy);

	if (mmi_chg == NULL){
		MMI_DEBUG("mmi_chg is NULL \n");
		return -ENODEV;
	}


	switch(psp) {

       case POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT:
               ret = hq_set_prop_system_temp_level(mmi_chg, val);
              break;

	default:
		ret = -EINVAL;
		break;
	}

	return ret;
}

#define CHARGE_FULL 4900000
static int mmi_battery_get_property(struct power_supply *psy,
				enum power_supply_property psp,
				union power_supply_propval *val)
{
	int ret = 0;

	struct mmi_charger *mmi_chg;
	mmi_chg = power_supply_get_drvdata(psy);



	if(mmi_chg == NULL || fg_ops == NULL || master_charger_ops == NULL)
	{
		MMI_DEBUG("NO FG\n");
		return -ENODATA;
	}


	switch (psp) {
	case POWER_SUPPLY_PROP_CYCLE_COUNT:
		val->intval = mmi_fg_get_cycle_count(fg_ops);
		break;
	case POWER_SUPPLY_PROP_CAPACITY:
		val->intval = mmi_fg_get_capacity(fg_ops);
		break;
	case POWER_SUPPLY_PROP_HEALTH:
		val->intval = mmi_fg_get_health(fg_ops);
		break;
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = mmi_fg_get_present(fg_ops);
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = mmi_fg_get_voltage(fg_ops);
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = mmi_fg_get_current_now(fg_ops);
		break;
	case POWER_SUPPLY_PROP_TECHNOLOGY:
		val->intval = POWER_SUPPLY_TECHNOLOGY_LION;
		break;
	case POWER_SUPPLY_PROP_TEMP:
		val->intval = mmi_fg_get_temp(fg_ops);
		break;
	case POWER_SUPPLY_PROP_CHARGE_FULL:
		val->intval = CHARGE_FULL;
		break;
	case POWER_SUPPLY_PROP_STATUS:

		val->intval = mmi_charger_get_status(master_charger_ops);


		if((val->intval == POWER_SUPPLY_STATUS_NOT_CHARGING ||
			val->intval == POWER_SUPPLY_STATUS_DISCHARGING) &&
			mmi_chg->chg_ic_info == SC89890H_CHG_IC &&
			mmi_chg->charging_node_status &&
			hvdcp_enable_status){
			val->intval = POWER_SUPPLY_STATUS_CHARGING;
		}

		break;

	case POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT:
		//ret = sgm4154x_get_prop_system_temp_level(sgm, val);
		val->intval = mmi_chg->system_temp_level;
		break;
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT_MAX:
		//ret = sgm4154x_get_prop_system_temp_level_max(sgm, val);
		val->intval = mmi_chg->thermal_levels;
		break;

	default:
		ret = -EINVAL;
		break;
	}

	return ret;
}

static int mmi_battery_property_is_writeable(struct power_supply *psy,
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

	case POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT:
		break;

	default:
		return -EINVAL;
	}
	return ret;
}

static enum power_supply_property mmi_battery_properties[] = {
	POWER_SUPPLY_PROP_CYCLE_COUNT,
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_CHARGE_FULL,
	POWER_SUPPLY_PROP_STATUS,

	POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT_MAX,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT,

};

static struct power_supply_desc mmi_batt_power_supply_desc = {
	.name = "battery",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = mmi_battery_properties,
	.num_properties = ARRAY_SIZE(mmi_battery_properties),
	.get_property = mmi_battery_get_property,
	.set_property = mmi_battery_set_property,
	.property_is_writeable = mmi_battery_property_is_writeable,
};

static int mmi_batt_power_supply_init(struct mmi_charger *mmi_chg,
							struct device *dev)
{
	struct power_supply_config psy_cfg = { .drv_data = mmi_chg,
						.of_node = dev->of_node, };

	mmi_chg->mmi_bat_psy = devm_power_supply_register(mmi_chg->dev,
						 &mmi_batt_power_supply_desc,
						 &psy_cfg);
	if (IS_ERR(mmi_chg->mmi_bat_psy))
		return -EINVAL;

	return 0;
}
/*****************************************************************
                * MORE ADD USB REGISTRATION *
 ****************************************************************/

enum {
	TYPEC_CC_ORIENTATION = 0,
	REAL_TYPE,
	CAPACITY_CTRL,
	SDM_SKIN_TEMP,
};


ssize_t mmi_charger_usb_show_attrs(struct device *dev,
                                struct device_attribute *attr, char *buf);
ssize_t mmi_charger_usb_store_attrs(struct device *dev,
                                struct device_attribute *attr, const char *buf, size_t count);

#define MMI_CHARGER_USB_ATTR(_name)                              \
{                                                                           \
        .attr = {.name = #_name, .mode = 0644},     \
        .show = mmi_charger_usb_show_attrs,                      \
        .store = mmi_charger_usb_store_attrs,                        \
}

static struct device_attribute mmi_charger_usb_attrs[] = {
	MMI_CHARGER_USB_ATTR(typec_cc_orientation),
	MMI_CHARGER_USB_ATTR(real_type),
	MMI_CHARGER_USB_ATTR(capacity_ctrl),
	MMI_CHARGER_USB_ATTR(sdm_skin_temp),
};

ssize_t mmi_charger_usb_show_attrs(struct device *dev, struct device_attribute *attr, char *buf)
{
	const ptrdiff_t offset = attr - mmi_charger_usb_attrs;
	int i = 0, ret = 0;
	int value = 0;
	union power_supply_propval pvalue;

	if (static_mmi_chg == NULL || static_mmi_chg->mmi_usb_psy == NULL) {
		MMI_DEBUG("charger is NULL \n");
		return -ENODEV;
	}

	switch (offset) {
	case TYPEC_CC_ORIENTATION:
		i += scnprintf(buf + i, PAGE_SIZE - i, "%d\n", static_mmi_chg->typec_cc_orientation);
		break;
	case REAL_TYPE:
		ret = power_supply_get_property(static_mmi_chg->mmi_usb_psy,POWER_SUPPLY_PROP_TX_ADAPTER, &pvalue);
		if(ret < 0)
			return ret;
		switch(pvalue.intval) {
			case POWER_SUPPLY_TYPE_USB:
				i += scnprintf(buf, PAGE_SIZE, "%s\n", "USB");
				break;
			case POWER_SUPPLY_TYPE_USB_CDP:
				i += scnprintf(buf, PAGE_SIZE, "%s\n", "CDP");
				break;
			case POWER_SUPPLY_TYPE_USB_DCP:
				i += scnprintf(buf, PAGE_SIZE, "%s\n", "DCP");
				break;
			case POWER_SUPPLY_TYPE_USB_PD:
				if(!static_mmi_chg->is_pd_status){
					i += scnprintf(buf, PAGE_SIZE, "%s\n", "NONE");
				}else {
					i += scnprintf(buf, PAGE_SIZE, "%s\n", "PD2.0");
				}
				break;
			case POWER_SUPPLY_TYPE_USB_PD_DRP:
				i += scnprintf(buf, PAGE_SIZE, "%s\n", "PD3.0");
				break;
			case POWER_SUPPLY_TYPE_USB_HVDCP:
				i += scnprintf(buf, PAGE_SIZE, "%s\n", "QC2.0");
				break;
			case POWER_SUPPLY_TYPE_USB_HVDCP_3:
				i += scnprintf(buf, PAGE_SIZE, "%s\n", "QC3.0");
				break;

			case POWER_SUPPLY_TYPE_USB_FLOAT:
				i += scnprintf(buf, PAGE_SIZE, "%s\n", "FLOAT");
				break;

			default:
				i += scnprintf(buf, PAGE_SIZE, "%s\n", "NONE");
				break;
		}
		break;

	case CAPACITY_CTRL:
		value = is_demo_mode;
		i += scnprintf(buf + i, PAGE_SIZE - i, "%d\n", value);
		MMI_DEBUG("CAPACITY_CTRL %s\n", value ? "enable" : "disable");
		break;


	case SDM_SKIN_TEMP:
		value = mmi_fg_get_sdm_skin_temp(static_mmi_chg->battery_info_drv);
		i += scnprintf(buf + i, PAGE_SIZE - i, "%d\n", value);
		break;

	default:
		return -EINVAL;
	}
	return i;
}

ssize_t mmi_charger_usb_store_attrs(struct device *dev, struct device_attribute *attr, const char *buf, size_t count)
{
	const ptrdiff_t offset = attr - mmi_charger_usb_attrs;
	int ret = 0;
	u32 store_value;

	if (static_mmi_chg == NULL) {
		MMI_DEBUG("static_mmi_chg is NULL \n");
		return -ENODEV;
	}

	if (buf == NULL || kstrtouint(buf, 10, &store_value)) {
		return -ENXIO;
	}

	MMI_DEBUG("store_value = %d \n", store_value);
	ret = count;

	switch (offset) {
	case TYPEC_CC_ORIENTATION:
		break;
	case REAL_TYPE:
		break;

	case CAPACITY_CTRL:
		//  1:open demo mode，0:close demo mode
		if (store_value == 1 && is_demo_mode == false) {
			pr_info("demo mode capacity_ctrl 1\n");
			is_demo_mode = true;
			schedule_delayed_work(&static_mmi_chg->demo_mode_monitor_work,
				msecs_to_jiffies(DEMO_MODE_WORK_RECHECK_DELAY_1S));
		} else if (store_value == 0){
			pr_info("demo mode capacity_ctrl 0\n");
			is_demo_mode = false;
			mmi_discharger_and_notcharging(MASTER_CHARGER_CONTROL, false);
			if(static_mmi_chg->is_pd_status){
				mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, false);
			}
		}
		break;


	case SDM_SKIN_TEMP:
		break;

	default:
		ret = -EINVAL;
		break;
	}
	return ret;
}

static int mmi_usb_create_attrs(struct device *dev)
{
	unsigned long i;
	int rc;

	for (i = 0; i < ARRAY_SIZE(mmi_charger_usb_attrs); i++) {
		rc = device_create_file(dev, &mmi_charger_usb_attrs[i]);
		if (rc)
			goto create_attrs_failed;
	}
	return rc;

create_attrs_failed:
	MMI_DEBUG("failed (%d)\n", rc);
	while (i--)
		device_remove_file(dev, &mmi_charger_usb_attrs[i]);
	return rc;
}
/*****************************************************************
                    * USB PSY REGISTRATION *
 ****************************************************************/
static enum power_supply_property mmi_charger_usb_props[] = {
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_CURRENT_MAX,
	POWER_SUPPLY_PROP_TYPE,
	POWER_SUPPLY_PROP_TX_ADAPTER,
	POWER_SUPPLY_PROP_VOLTAGE_MAX,
};

static int mmi_charger_usb_get_prop(struct power_supply *psy,
		enum power_supply_property psp,
		union power_supply_propval *val)
{
	int ret = 0;
	struct mmi_charger *mmi_chg;

	int temp_type_value = POWER_SUPPLY_TYPE_UNKNOWN;

	val->intval = 0;

	mmi_chg = power_supply_get_drvdata(psy);

	if((mmi_chg == NULL) || master_charger_ops == NULL||
			slave_charger_ops == NULL){
		MMI_DEBUG("no device\n");
		return -EINVAL;
	}

	switch (psp) {
	case POWER_SUPPLY_PROP_PRESENT:

		val->intval = mmi_charger_get_online(master_charger_ops, NON_REAL_TIME);

		break;
	case POWER_SUPPLY_PROP_MODEL_NAME:
		if(mmi_chg->usb_model_name)
			val->strval = mmi_chg->usb_model_name;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		ret = mmi_get_usb_vbus(&val->intval);
		if (ret < 0)
			return ret;
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		ret = mmi_charger_get_input_curr_lim(master_charger_ops);
		if (ret < 0)
			return ret;
		val->intval = ret;
		break;
	case POWER_SUPPLY_PROP_TYPE:
		// val->intval = mmi_charger_get_charger_type(master_charger_ops);
		break;
	case POWER_SUPPLY_PROP_TX_ADAPTER:
		temp_type_value = mmi_charger_get_type(master_charger_ops);
		switch(temp_type_value) {
			case POWER_SUPPLY_TYPE_USB:
				mmi_charger_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB;
				break;
			case POWER_SUPPLY_TYPE_USB_CDP:
				mmi_charger_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB_CDP;
				break;
			case POWER_SUPPLY_TYPE_USB_HVDCP:
			case POWER_SUPPLY_TYPE_USB_DCP:
				mmi_charger_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB_DCP;
				break;
			default:
				mmi_charger_usb_psy_desc.type = POWER_SUPPLY_TYPE_UNKNOWN;
				break;
		}
		val->intval = temp_type_value;
		if(mmi_chg->is_pd_status){
			val->intval = POWER_SUPPLY_TYPE_USB_PD;
			mmi_charger_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB_PD;
		}else if(mmi_chg->is_qc20_status){
			val->intval = POWER_SUPPLY_TYPE_USB_HVDCP;
			mmi_charger_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB_DCP;
		}else if(mmi_chg->is_qc30_status){
			mmi_charger_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB_DCP;
			val->intval = POWER_SUPPLY_TYPE_USB_HVDCP_3;
		}

		if(mmi_charger_get_online(master_charger_ops, NON_REAL_TIME) && (mmi_charger_usb_psy_desc.type == POWER_SUPPLY_TYPE_UNKNOWN)){
			mmi_charger_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB;
			val->intval = POWER_SUPPLY_TYPE_USB_FLOAT;
		}
		if(!mmi_charger_get_online(master_charger_ops, NON_REAL_TIME) && (mmi_charger_usb_psy_desc.type == POWER_SUPPLY_TYPE_UNKNOWN)){
			mmi_charger_usb_psy_desc.type = POWER_SUPPLY_TYPE_USB_PD;
		}
		break;

	case POWER_SUPPLY_PROP_ONLINE:
		// mmi_get_usb_vbus(&vbus_value);

		if(hvdcp_enable_status && mmi_chg->chg_ic_info == SC89890H_CHG_IC){
			val->intval = mmi_charger_get_vbus_gd(master_charger_ops, NON_REAL_TIME);
		}else{
			val->intval = mmi_charger_get_online(master_charger_ops, NON_REAL_TIME);
		}

		break;
	case POWER_SUPPLY_PROP_VOLTAGE_MAX:
		val->intval = mmi_chg->max_voltage;
		break;
	case POWER_SUPPLY_PROP_CURRENT_MAX:
		val->intval = mmi_chg->max_current;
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

static int mmi_charger_usb_set_prop(struct power_supply *psy,
		enum power_supply_property psp,
		const union power_supply_propval *val)
{
	int rc = 0;
	struct mmi_charger *mmi_chg = static_mmi_chg;
	switch (psp) {
		case POWER_SUPPLY_PROP_MODEL_NAME:
			mmi_chg->usb_model_name = val->strval;
		break;
	default:
		// MMI_DEBUG("Set prop %d is not supported in usb psy\n",psp);
		rc = -EINVAL;
		break;
	}

	return rc;
}

static int mmi_charger_usb_prop_is_writeable(struct power_supply *psy,
		enum power_supply_property psp)
{
	switch (psp) {
//	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
//	case POWER_SUPPLY_PROP_POWER_NOW:
//		return 1;
	default:
		break;
	}

	return 0;
}

static char *mmi_charger_charger_supplied_to[] = {
	"battery",
};

static struct power_supply_desc mmi_charger_usb_psy_desc = {
	.name = "usb",
	.type = POWER_SUPPLY_TYPE_USB_PD,
	.properties = mmi_charger_usb_props,
	.num_properties = ARRAY_SIZE(mmi_charger_usb_props),
	.get_property = mmi_charger_usb_get_prop,
	.set_property = mmi_charger_usb_set_prop,
	.property_is_writeable = mmi_charger_usb_prop_is_writeable,
};

static int mmi_usb_power_supply_init(struct mmi_charger *mmi_chg,
							struct device *dev)
{
	struct power_supply_config usb_cfg = {};

	usb_cfg.drv_data = mmi_chg;
	usb_cfg.of_node = dev->of_node;

	usb_cfg.supplied_to = mmi_charger_charger_supplied_to;
	usb_cfg.num_supplicants = ARRAY_SIZE(mmi_charger_charger_supplied_to);

	mmi_chg->mmi_usb_psy = devm_power_supply_register(mmi_chg->dev,
						  &mmi_charger_usb_psy_desc,
						  &usb_cfg);
	if (IS_ERR(mmi_chg->mmi_usb_psy)) {
		MMI_DEBUG("Couldn't register USB power supply\n");
		return PTR_ERR(mmi_chg->mmi_usb_psy);
	}

	return 0;
}

/*   add get usb_conn_therm end */
int mmi_get_iio_channel(struct mmi_charger *mmi_chg, const char *propname,
					struct iio_channel **chan)
{
	int ret = 0;

	MMI_DEBUG("of_node = %s\n", mmi_chg->dev->of_node->name);

	ret = of_property_match_string(mmi_chg->dev->of_node,
					"io-channel-names", propname);
	if (ret < 0) {
		pr_err("mmi_chg: %s: iio chan pase dtsi error  ret = %d\n", __func__, ret);
		return ret;
	}
	*chan = iio_channel_get(mmi_chg->dev, propname);
	if (IS_ERR(*chan)) {
		ret = PTR_ERR(*chan);
		if (ret != -EPROBE_DEFER)
			pr_err("mmi_chg: %s: %s channel unavailable, %d\n", __func__, propname, ret);
		*chan = NULL;
	}
	return ret;
}

/* add adc begin */
int mmi_parse_dt_adc_channels(struct mmi_charger *mmi_chg)
{
	int ret = 0, val;

	int irqn, irq_gpio;

	struct device_node *np = mmi_chg->dev->of_node;
	ret = mmi_get_iio_channel(mmi_chg, "pmk8350_batt_id", &mmi_chg->pmk8350_batt_id);
	if (ret < 0) {
		MMI_DEBUG("ERROR:Failed to parse adc channel %s;rc = %d\n", "pmk8350_batt_id", ret);
		return ret;
	} else {
		MMI_DEBUG("pmk8350_batt_id = %x\n", mmi_chg->pmk8350_batt_id);
	}

	ret = mmi_get_iio_channel(mmi_chg, "usb_vbus", &mmi_chg->usb_vbus);
	if (ret < 0) {
		MMI_DEBUG("ERROR:Failed to parse adc channel %s;rc = %d\n", "usb_vbus", ret);
		return ret;
	} else {
		MMI_DEBUG("usb_vbus = %x\n", mmi_chg->usb_vbus);
	}

	irq_gpio = of_get_named_gpio(mmi_chg->dev->of_node, "mmi_chg,irq-gpio", 0);
	if (!gpio_is_valid(irq_gpio))
	{
		dev_err(mmi_chg->dev, "%s: %d gpio get failed\n", __func__, irq_gpio);
		return -EINVAL;
	}
	ret = gpio_request(irq_gpio, "mmi-charger irq pin");
	if (ret) {
		dev_err(mmi_chg->dev, "%s: %d gpio request failed\n", __func__, irq_gpio);
		return ret;
	}
	gpio_direction_input(irq_gpio);
	irqn = gpio_to_irq(irq_gpio);
	if (irqn < 0) {
		dev_err(mmi_chg->dev, "%s:%d gpio_to_irq failed\n", __func__, irqn);
		return irqn;
	}
	mmi_chg->irq = irqn;

	/*for jeita*/
	if (of_property_read_u32(np, "temp_t3_thres", &val) >= 0)
		mmi_chg->jeita_data.temp_t3_thres = val;
	else {
		MMI_DEBUG("use default TEMP_T3_THRES:%d\n",
			JIETA_TEMP_T3_THRES);
		mmi_chg->jeita_data.temp_t3_thres = JIETA_TEMP_T3_THRES;
	}

	if (of_property_read_u32(np, "temp_t2_thres", &val) >= 0)
		mmi_chg->jeita_data.temp_t2_thres = val;
	else {
		MMI_DEBUG("use default TEMP_T2_THRES:%d\n",
			JIETA_TEMP_T2_THRES);
		mmi_chg->jeita_data.temp_t2_thres = JIETA_TEMP_T2_THRES;
	}

	if (of_property_read_u32(np, "temp_t1_thres", &val) >= 0)
		mmi_chg->jeita_data.temp_t1_thres = val;
	else {
		MMI_DEBUG("use default TEMP_T1_THRES:%d\n",
			JIETA_TEMP_T1_THRES);
		mmi_chg->jeita_data.temp_t1_thres = JIETA_TEMP_T1_THRES;
	}

	if (of_property_read_u32(np, "temp_t0_thres", &val) >= 0)
		mmi_chg->jeita_data.temp_t0_thres = val;
	else {
		MMI_DEBUG("use default TEMP_T0_THRES:%d\n",
			JIETA_TEMP_T0_THRES);
		mmi_chg->jeita_data.temp_t0_thres = JIETA_TEMP_T0_THRES;
	}

	return ret;
}
/* add adc end */

int mmi_parse_dt_misc(struct mmi_charger *mmi_chg)
{
	int ret, byte_len;

	if (of_find_property(mmi_chg->dev->of_node, "battery,thermal-mitigation", &byte_len)) {
		mmi_chg->thermal_mitigation = devm_kzalloc(mmi_chg->dev, byte_len,
			GFP_KERNEL);

		if (mmi_chg->thermal_mitigation == NULL)
			return -ENOMEM;

		mmi_chg->thermal_levels = byte_len / sizeof(u32);
		ret = of_property_read_u32_array(mmi_chg->dev->of_node,
				"battery,thermal-mitigation",
				mmi_chg->thermal_mitigation,
				mmi_chg->thermal_levels);
		if (ret < 0) {
			dev_err(mmi_chg->dev,
				"Couldn't read threm limits rc = %d\n", ret);
			return ret;
		}
	}
	return 0;
}

/*  add get batt_id  begin*/
#define BID_RPULL_OHM		100000
#define BID_VREF_MV			1600
int mmi_get_batt_id_ohm(unsigned int *batt_id_ohm)
{
	int ret, batt_id_mv;
	static int batt_id_adc;
	int64_t denom;
	struct mmi_charger *mmi_chg = static_mmi_chg;

	if (mmi_chg == NULL || mmi_chg->pmk8350_batt_id == NULL) {
		pr_err("mmi_chg: %s: static mmi_chg fail | mmi_chg->pmk8350_batt_id is NULL", __func__);
		return -EINVAL;
	}

	/* Read battery-id */
	ret = iio_read_channel_processed(mmi_chg->pmk8350_batt_id, &batt_id_mv);
	if (ret < 0) {
		MMI_DEBUG("Failed to read BATT_ID over ADC, ret=%d\n", ret);
		return ret;
	}
	MMI_DEBUG("read batt_id_mv =%d\n", batt_id_mv);

	batt_id_adc = batt_id_mv;

	// get_hardware_info_data(HWID_BATERY_ID, "SNYSCA6");
	// get_hardware_info_data(HWID_BATERY_ID_ADC, &batt_id_adc);
	// pr_info("cw2217-charger: %s: read BATT_ID_ADC = %d\n", __func__, batt_id_adc);

	batt_id_mv = div_s64(batt_id_mv, 1000);
	if (batt_id_mv == 0) {
		pr_err("mmi_bat: %s: batt_id_mv = 0 from ADC\n", __func__);
		return 0;
	}

	denom = div64_s64(BID_VREF_MV * 1000, batt_id_mv) - 1000;
	if (denom <= 0) {
		/* batt id connector might be open, return 0 kohms */
		return 0;
	}

	*batt_id_ohm = div64_u64(BID_RPULL_OHM * 1000 + denom / 2, denom) - 1000;

	return 0;
}

static int mmi_get_usb_vbus(unsigned int *usb_vbus)
{
	int ret, vbus_mv;
	struct mmi_charger *mmi_chg = static_mmi_chg;
	if (mmi_chg == NULL || mmi_chg->usb_vbus == NULL) {
		MMI_DEBUG("mmi_chg: static mmi_chg fail | mmi_chg->usb_vbus is NULL");
		return -EINVAL;
	}

	/* Read usb_vbus */
	ret = iio_read_channel_processed(mmi_chg->usb_vbus, &vbus_mv);
	if (ret < 0) {
		MMI_DEBUG("mmi_chg: Failed to read usb_adc_vbus over ADC, ret=%d\n", ret);
		return ret;
	}

	vbus_mv = div_s64(vbus_mv, 1000);
	if (vbus_mv == 0) {
		MMI_DEBUG("sm_bat: vbus_adc_mv = 0 from ADC\n");
		return 0;
	}

	*usb_vbus = div_u64(vbus_mv * 92 , 10) ;

	return 0;
}

struct mmi_charger* get_mmi_charger(void)
{
    return static_mmi_chg;
}
EXPORT_SYMBOL(get_mmi_charger);


void mmi_charger_do_power_supply_changed(void)
{
	if(fg_ops == NULL || master_charger_ops == NULL || slave_charger_ops == NULL){
		MMI_DEBUG("no devices\n");
		return;
	}

	if(static_mmi_chg->mmi_usb_psy != NULL)
		power_supply_changed(static_mmi_chg->mmi_usb_psy);
}
EXPORT_SYMBOL(mmi_charger_do_power_supply_changed);



void mmi_charger_update_charging_status(void)
{
	if(fg_ops == NULL || master_charger_ops == NULL || slave_charger_ops == NULL){
		MMI_DEBUG("no devices\n");
		return;
	}
	static_mmi_chg->is_qc20_status = false;
	static_mmi_chg->is_qc30_status = false;


	if(static_mmi_chg->mmi_usb_psy)
		power_supply_changed(static_mmi_chg->mmi_usb_psy);

}
EXPORT_SYMBOL(mmi_charger_update_charging_status);


int charger_driver_add(struct charging_info_ops *charger_driver_info)
{
	int i;

	/* check parameter */
	if (charger_driver_info == NULL)
		return -1;

	for (i = 1; i < CHARGER_DRV_MAX_COUNT; i++) {
		/* add charger driver into list */
		if (charging_info_drv_list[i].charging_info_name == NULL) {
			memcpy(&charging_info_drv_list[i],charger_driver_info,sizeof(struct charging_info_ops));
		}
		if (strcmp(charging_info_drv_list[i].charging_info_name,
			charger_driver_info->charging_info_name) == 0)
			return 1;	/* driver exist */
	}

	return 0;
}
EXPORT_SYMBOL(charger_driver_add);

int battery_driver_add(struct battery_info_ops *battery_driver_info)
{
	int i;

	/* check parameter */
	if (battery_driver_info == NULL)
		return -1;

	for (i = 1; i < CHARGER_DRV_MAX_COUNT; i++) {
		/* add battery driver into list */
		if (battery_info_drv_list[i].battery_info_name == NULL) {
			memcpy(&battery_info_drv_list[i],battery_driver_info, sizeof(struct battery_info_ops));
			break;
		}
		if (strcmp(battery_info_drv_list[i].battery_info_name,
			battery_driver_info->battery_info_name) == 0)
			return 1;	/* driver exist */
	}

	return 0;
}
EXPORT_SYMBOL(battery_driver_add);

static const unsigned int mmi_charger_extcon_cable[] = {
	EXTCON_USB,
	EXTCON_USB_HOST,
	EXTCON_NONE,
};

void regualator_ops_for_charger(bool enable)
{
	struct regulator *qusb_phy0_reg;
	struct mmi_charger *mmi_chg = static_mmi_chg;

	qusb_phy0_reg = devm_regulator_get(mmi_chg->dev, "qusb@162b000");
	if(!qusb_phy0_reg){
		MMI_DEBUG("qusb_phy0_reg == NULL\n");
		return;
	}

	if(!regulator_is_enabled(qusb_phy0_reg) && enable)
	{
		regulator_enable(qusb_phy0_reg);
	}  else  if(regulator_is_enabled(qusb_phy0_reg) && !enable) {
		regulator_disable(qusb_phy0_reg);
	}
}
EXPORT_SYMBOL(regualator_ops_for_charger);


static void mmi_chg_init_work(struct work_struct *work)
{
	int ret, vbus_gd ,online;
	int charge_type;

	struct mmi_charger *mmi_chg = container_of(work, struct mmi_charger, init_work);
	if(IS_ERR(mmi_chg)){
		MMI_DEBUG("mmi_charger is find error.\n");
		return;
	}

	extcon_set_state_sync(mmi_chg->extcon, EXTCON_USB, false);
	extcon_set_state_sync(mmi_chg->extcon, EXTCON_USB_HOST, false);

	msleep(500);


	mmi_charger_get_charger_state(master_charger_ops);
	vbus_gd = mmi_charger_get_vbus_gd(master_charger_ops, REAL_TIME);
	online = mmi_charger_get_online(master_charger_ops, REAL_TIME);
	if(vbus_gd)
	{

		if(!mmi_chg->is_pd_status && !mmi_chg->is_qc20_status){
			ret =  mmi_charger_set_rerun_apsd(master_charger_ops);
		}

		while(!online){
			msleep(50);
			online = mmi_charger_get_online(master_charger_ops, REAL_TIME);
		}

		while(!mmi_charger_get_detect_is_done(master_charger_ops)){
			msleep(50);
		}
		charge_type = mmi_charger_get_type(master_charger_ops);
		switch(charge_type) {
			case POWER_SUPPLY_TYPE_USB:
			case POWER_SUPPLY_TYPE_USB_CDP:
				extcon_set_state_sync(mmi_chg->extcon, EXTCON_USB, true);

			case POWER_SUPPLY_TYPE_USB_DCP:
				if( mmi_chg->chg_ic_info == SGM41542_CHG_IC &&
				!mmi_chg->is_qc20_status &&
				!mmi_chg->is_pd_status){
					schedule_delayed_work(&mmi_chg->charge_detect_delayed_work, 100);
				}

				break;

			default:
				break;
		}
	}
}
//

static int mmi_charger_extcon_init(struct mmi_charger *mmi_chg)
{
	int rc;

	/* extcon registration */
	mmi_chg->extcon = devm_extcon_dev_allocate(mmi_chg->dev, mmi_charger_extcon_cable);
	if (IS_ERR(mmi_chg->extcon)) {
		rc = PTR_ERR(mmi_chg->extcon);
		dev_err(mmi_chg->dev, "failed to allocate extcon device rc=%d\n",
				rc);
		return rc;
	}

	rc = devm_extcon_dev_register(mmi_chg->dev, mmi_chg->extcon);
	if (rc < 0) {
		dev_err(mmi_chg->dev, "failed to register extcon device rc=%d\n",
				rc);
		return rc;
	}

	return rc;
}


static void set_charge_volt_current(struct charging_info_ops *charger_ops, int input_uv_limit, int input_ua_limit,
		int charging_voltage_limit, int charging_current_limit)
{
	MMI_DEBUG("before curr_in_limit = %d, curr_out = %d, input_volt_lim = %d\n",
		mmi_charger_get_input_curr_lim(charger_ops), mmi_charger_get_ichrg_curr(charger_ops),
		mmi_charger_get_input_volt_lim(charger_ops));


	mmi_charger_set_input_volt_lim(charger_ops, input_uv_limit);
	mmi_charger_set_input_curr_lim(charger_ops, input_ua_limit);
	mmi_charger_set_chrg_volt(charger_ops, charging_voltage_limit);
	mmi_charger_set_ichrg_curr(charger_ops, charging_current_limit);

#if 0
	MMI_DEBUG("after curr_in_limit = %d, curr_out = %d \n",
		mmi_charger_get_input_curr_lim(charger_ops), mmi_charger_get_ichrg_curr(charger_ops));
	MMI_DEBUG("after input_volt_lim = %d \n", mmi_charger_get_input_volt_lim(charger_ops));
#endif
}



int mmi_charger_set_pd_power_cap(int select_ua, int select_uv)
{
	// struct mmi_charger_state state;
	int ret = 0;

	if(select_uv < POWER_VOL_LIMIT_MIN)
		select_uv = POWER_VOL_LIMIT_MIN;

	//set charge parameters
	// mmi_charger_get_state(master_charger_ops, state);

	static_mmi_chg->pd_ua = select_ua;


	static_mmi_chg->pd_uv = select_uv;


	MMI_DEBUG("[ua=%d][uv=%d]\n", select_ua, select_uv);
	if(((select_uv/1000)*(select_ua/1000)) < 7000000){
		static_mmi_chg->phone_pd_status = true;
		mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, true);

		set_charge_volt_current(master_charger_ops, 4500000, 1200000,
			4450000, 1000000);

	} else {

		set_charge_volt_current(master_charger_ops, select_uv, select_ua/4,
			4450000, select_uv/4);

	}


	return ret;
}
EXPORT_SYMBOL(mmi_charger_set_pd_power_cap);


static bool detect_is_demo_mode(void)
{
	struct mmi_charger *mmi_chg = static_mmi_chg;
	union power_supply_propval soc_val = {0,};
	int rc = 0;

	if (is_demo_mode) {
		rc = power_supply_get_property(mmi_chg->mmi_bat_psy, POWER_SUPPLY_PROP_CAPACITY, &soc_val);
		if (rc < 0) {
			pr_err("demo mode not get battry capacity\n");
		}

		if (soc_val.intval >= max_batt_charge_soc) {
			mmi_chg->charging_node_status = false;
			mmi_charger_set_disable_charger(master_charger_ops);
			mmi_charger_set_disable_charger(slave_charger_ops);
			MMI_DEBUG("detect_is_demo_mode\n");
			return true;
		} else if (soc_val.intval < max_batt_charge_soc) {
			mmi_chg->charging_node_status = true;
			mmi_charger_set_enable_charger(master_charger_ops);
		}
	}

	return 0;
}


void mmi_discharger_and_notcharging(int chg_type_name, bool enable)
{

	if(detect_is_demo_mode())
		return;


	MMI_DEBUG("[chg_type_name:%s][enable:%d]\n",chg_type_name?"slave_charge":"master_charge", enable);
	if(chg_type_name == MASTER_CHARGER_CONTROL){
		if(enable){
			mmi_charger_set_disable_charger(master_charger_ops);
			mmi_charger_set_hiz_en(master_charger_ops, true);
		}else{
			mmi_charger_set_enable_charger(master_charger_ops);
			mmi_charger_set_hiz_en(master_charger_ops, false);
			schedule_work(&static_mmi_chg->init_work);
		}
	}
	else if(chg_type_name == SLAVE_CHARGER_CONTROL){
		if(enable){
			mmi_charger_set_disable_charger(slave_charger_ops);
			mmi_charger_set_hiz_en(slave_charger_ops, true);
		}else{
			mmi_charger_set_enable_charger(slave_charger_ops);
			mmi_charger_set_hiz_en(slave_charger_ops, false);
		}
	}
}
EXPORT_SYMBOL(mmi_discharger_and_notcharging);



#define DEMO_MODE_PARTITION  "/dev/block/bootdevice/by-name/oemowninfo"
#define DEMO_MODE_DATA_SIZE 32
#define DEMO_MODE_DATA_OFFSET  1049664 /* 1025 x 1024+64 */
#define DEMO_MODE_WORK_RECHECK_DELAY_30S 30000	/* 30 sec */
static int last_data_num = 0;

#if 0
static int demo_mode_data_parse(unsigned char* demo_mode_data)
{
	int i;

	for (i = 0; i < DEMO_MODE_DATA_SIZE - 2; i++) {
		if (demo_mode_data[i] != '\0') {
			if (demo_mode_data[i + 1] == '\0') {
				return demo_mode_data[i] - '0';
			} else if (demo_mode_data[i + 2] == '\0'){
				return (demo_mode_data[i] - '0') * 10 + (demo_mode_data[i + 1] - '0');
			} else {
				return 100;
			}
		}
	}

	return -1;
}
#endif

static int demo_mode_get_data_from_partition()
{
	int nResult = 0;
	int data_num = 0;
	struct file *filp = NULL;
	unsigned char demo_mode_data[DEMO_MODE_DATA_SIZE]={0};
	loff_t pos = DEMO_MODE_DATA_OFFSET;

	filp = filp_open(DEMO_MODE_PARTITION, O_RDONLY, 0640);
	if (IS_ERR(filp)) {
		MMI_DEBUG("Failed open file=%s, ret=%p, IS_ERR=%d\n", DEMO_MODE_PARTITION, filp, IS_ERR(filp));
		return PTR_ERR(filp);
	}
	nResult = kernel_read(filp, demo_mode_data, DEMO_MODE_DATA_SIZE, &pos);
	if (nResult) {
		MMI_DEBUG("Demo mode read data success!\n");
	} else {
		MMI_DEBUG("Demo mode cannot read data!\n");
	}
	filp_close(filp, NULL);

	nResult = kstrtoint(demo_mode_data,10,&data_num);
	if(nResult < 0){
		MMI_DEBUG("Demo mode parse data error!\n");
		is_demo_mode = false;
		return nResult;
	}

	if(data_num >= 100 || data_num == 0)
		max_batt_charge_soc = 100;
	else if(data_num <= 30)
		max_batt_charge_soc = 30;
	else
		max_batt_charge_soc = data_num;

	if (last_data_num != data_num) {
		last_data_num = data_num;
		MMI_DEBUG("demo_mode_data = %s, max_batt_charge_soc:%d, data_num:%d, is_demo_mode:%d\n",
			demo_mode_data, max_batt_charge_soc, data_num, is_demo_mode);
	}

	return 0;
}


static void charger_demo_mode_monitor_work(struct work_struct *work)
{
	struct mmi_charger * mmi_chg = NULL;
	struct delayed_work *demo_mode_monitor_work = NULL;

	demo_mode_monitor_work = container_of(work, struct delayed_work, work);
	if(demo_mode_monitor_work == NULL) {
		pr_err("Cann't get demo_mode_monitor_work\n");
		return;
	}

	mmi_chg = container_of(demo_mode_monitor_work, struct mmi_charger, demo_mode_monitor_work);
	if (mmi_chg == NULL) {
		pr_err("Cann't get mmi_chg \n");
		return;
	}

	demo_mode_get_data_from_partition();

	if (is_demo_mode) {
		schedule_delayed_work(&mmi_chg->demo_mode_monitor_work,
			msecs_to_jiffies(DEMO_MODE_WORK_RECHECK_DELAY_30S));
	}
}



int qc3_step_charge_func(int step)
{
	int i = 0;
	if (step == 0) {
		return 0;
	}
	mmi_charger_enable_qc30_hvdcp(master_charger_ops);
	if(step > 0){
		for (i=0; i< step; i++) {
			mmi_charger_set_qc30_step_up_vbus(master_charger_ops);
		}
	} else {
		for (i=0; step > i; i--) {
			mmi_charger_set_qc30_step_down_vbus(master_charger_ops);
		}
	}
	return 1;
}


static int qc_enable_func(void)
{
	int vbus_vol = 0;
	struct mmi_charger * mmi_chg = static_mmi_chg;

	mmi_charger_set_disable_charger(slave_charger_ops);
	mmi_charger_set_hiz_en(slave_charger_ops, true);

	mmi_charger_set_input_volt_lim(master_charger_ops, HVDCP_VINDPM_VOL);
	mmi_charger_set_input_volt_lim(slave_charger_ops, HVDCP_VINDPM_VOL);


	mmi_charger_enable_qc20_hvdcp_9v(master_charger_ops);//enable 9V

	mmi_charger_set_input_curr_lim(master_charger_ops, is_evt_board_id?HVDCP_INPUT_CURRENT/4:HVDCP_INPUT_CURRENT/2);
	mmi_charger_set_ichrg_curr(master_charger_ops, is_evt_board_id?HVDCP_OUTPUT_CURRENT/4:HVDCP_OUTPUT_CURRENT/2);
	mmi_charger_set_input_curr_lim(slave_charger_ops, is_evt_board_id?(HVDCP_INPUT_CURRENT*3)/4:HVDCP_INPUT_CURRENT/2);
	mmi_charger_set_ichrg_curr(slave_charger_ops, is_evt_board_id?(HVDCP_OUTPUT_CURRENT*3)/4:HVDCP_OUTPUT_CURRENT/2);

	mmi_charging_info_get_chg_ic_register(master_charger_ops);
	msleep(1000);
	mmi_get_usb_vbus(&vbus_vol);
	mmi_chg->vbus_vol = vbus_vol;

	g_check_qc_count = QC_DETECT_FALSE;
	if(mmi_chg->vbus_vol < 1000){
		g_check_qc_count = QC_DETECT_ERROR;
		return QC_DETECT_ERROR;
	}else if(mmi_chg->vbus_vol > HVDCP_MIN_VOL) {
		return QC_DETECT_TURE;
	}

	return QC_DETECT_FALSE;
}



static void qc2_detect_delayed_work_func(struct work_struct *work)
{
	struct mmi_charger * mmi_chg = NULL;
	struct delayed_work *qc2_detect_delayed_work = NULL;
	int i = 0;

	qc2_detect_delayed_work = container_of(work, struct delayed_work, work);
	if(qc2_detect_delayed_work == NULL) {
		pr_err("Cann't get qc2_detect_delayed_work\n");
		return;
	}

	mmi_chg = container_of(qc2_detect_delayed_work, struct mmi_charger, qc2_detect_delayed_work);
	if (mmi_chg == NULL) {
		pr_err("Cann't get mmi_chg \n");
		return;
	}
	if(!mmi_chg->is_pd_status)
	{

		for (i = 0; i < 3; i++){
			if(!(qc_enable_func() == QC_DETECT_FALSE)){
				break;
			}
		}

		MMI_DEBUG("pd:%d, type:%d, g_check_qc_count:%d, vbus_vol:%d.\n",
			mmi_chg->is_pd_status, mmi_charger_usb_psy_desc.type,
			i, mmi_chg->vbus_vol);


		check_qc_status(mmi_chg);

		//qc3_step_charge_func(0);
	}

	return;
}


/* sw thermal */
void do_thermal_state_machine(struct mmi_charger *mmi_chg)
{

	//int i;
	static int last_system_temp_level = 0;
	struct charger_data *pdata = &mmi_chg->chg_data;
#if 0
	for(i= 0;i<mmi_chg->thermal_levels;i++) {
			pdata->thermal_charging_current_limit = mmi_chg->thermal_mitigation[i];
			MMI_DEBUG("[SW_THERMAL]:[thermal_charging_current_limit:%d][system_temp_level:%d]\n",pdata->thermal_charging_current_limit,mmi_chg->system_temp_level);
	}
#endif
	pdata->thermal_charging_current_limit = mmi_chg->thermal_mitigation[mmi_chg->system_temp_level];

	if(last_system_temp_level != mmi_chg->system_temp_level){
		MMI_DEBUG("[SW_THERMAL]:[last_thermal_charging_current_limit:%d][last_system_temp_level:%d][thermal_charging_current_limit:%d][system_temp_level:%d]\n",
		mmi_chg->thermal_mitigation[last_system_temp_level],
		last_system_temp_level,
		pdata->thermal_charging_current_limit,
		mmi_chg->system_temp_level);
	}
	last_system_temp_level = mmi_chg->system_temp_level;

}
/* sw jeita */
void do_sw_jeita_state_machine(struct charger_data *pdata)
{
	struct charger_custom_data *jeita_data = &static_mmi_chg->jeita_data;
	/* JEITA battery temp Standard */
	if (static_mmi_chg->battery_temp > jeita_data->temp_t3_thres) {
		/* [55 >) */
		MMI_DEBUG("[SW_JEITA] Battery Temperature above %d !!\n",jeita_data->temp_t3_thres);
		static_mmi_chg->is_can_charging = false;
		pdata->charging_voltage_limit = 4200000;
	} else if (static_mmi_chg->battery_temp >= jeita_data->temp_t2_thres) {
		/* [45, 55)*/
		MMI_DEBUG("[SW_JEITA] Battery Normal Temperature between %d and %d !!\n",
			jeita_data->temp_t2_thres,jeita_data->temp_t3_thres);

		static_mmi_chg->is_can_charging = true;
		pdata->jeita_current_limit = 2400000;
		pdata->charging_voltage_limit = 4200000;

	} else if (static_mmi_chg->battery_temp >= jeita_data->temp_t1_thres) {
		/* [15,45) */
		MMI_DEBUG("[SW_JEITA] Battery Temperature between %d and %d !!\n",
			jeita_data->temp_t1_thres,jeita_data->temp_t2_thres);

		static_mmi_chg->is_can_charging = true;
		pdata->jeita_current_limit = 3960000;
		pdata->charging_voltage_limit = 4450000;

	} else if (static_mmi_chg->battery_temp >= jeita_data->temp_t0_thres) {
		/* [0, 15) */
		MMI_DEBUG("[SW_JEITA] Battery Temperature between %d and %d !!\n",
			jeita_data->temp_t0_thres,jeita_data->temp_t1_thres);

		static_mmi_chg->is_can_charging = true;
		pdata->jeita_current_limit = 960000;
		pdata->charging_voltage_limit = 4450000;

	} else {
		/* (< 0) */
		MMI_DEBUG("[SW_JEITA] Battery below low Temperature(%d) !!\n",jeita_data->temp_t0_thres);
		static_mmi_chg->is_can_charging = false;
	}
}


static void pd_charge_type_do_charging(struct mmi_charger *mmi_chg, int select_ua)
{
	int vbat = mmi_fg_get_voltage(static_mmi_chg->battery_info_drv);
	int uisoc = mmi_fg_get_capacity(static_mmi_chg->battery_info_drv);

	int current_now = mmi_fg_get_current_now(static_mmi_chg->battery_info_drv);

	struct charger_data *pdata = &mmi_chg->chg_data;


	if((((uisoc > CV_STATUS_UISOC) || (vbat >= CV_STATUS_VBAT && (current_now * 1000 <= CV_HIZ_SLAVE_CHG_CURRENT))) && (!mmi_chg->phone_pd_status)))
	{

		MMI_DEBUG("PD CV\n");
		// hiz slave charge and set master charge
		mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, true);
		// master charge
		mmi_charger_set_input_curr_lim(master_charger_ops, mmi_chg->pd_ua);
		mmi_charger_set_chrg_volt(master_charger_ops, pdata->charging_voltage_limit);
		mmi_charger_set_ichrg_curr(master_charger_ops, select_ua);
		// set_charge_volt_current(master_charger_ops, mmi_chg->pd_uv, mmi_chg->pd_ua,
		// 		pdata->charging_voltage_limit, select_ua);

	}else if(uisoc >= CV_STATUS_UISOC_SOON && uisoc <= CV_STATUS_UISOC && !is_evt_board_id){
		MMI_DEBUG("PD CV SOON\n");
		mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, false);
		set_charge_volt_current(master_charger_ops, mmi_chg->pd_uv, (mmi_chg->pd_ua*3)/4,
				pdata->charging_voltage_limit, (select_ua*3)/4);
		set_charge_volt_current(slave_charger_ops, mmi_chg->pd_uv, mmi_chg->pd_ua/4,
				pdata->charging_voltage_limit, select_ua/4);
	}
	else if(mmi_chg->phone_pd_status){
		MMI_DEBUG("PD CTOC\n");
		mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, true);

		set_charge_volt_current(master_charger_ops, 4500000, 1200000,
			pdata->charging_voltage_limit, 1000000);
	}else {
		MMI_DEBUG("PD CC\n");

		if (select_ua <= CC_HIZ_SLAVE_CHG_CURRENT) {
			// master charge
			set_charge_volt_current(master_charger_ops, mmi_chg->pd_uv, mmi_chg->pd_ua,
				pdata->charging_voltage_limit, select_ua);
			// disable slave charge
			mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, true);
		} else {
			// enable slave charge
			mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, false);
			// master charge
			set_charge_volt_current(master_charger_ops, mmi_chg->pd_uv, is_evt_board_id?mmi_chg->pd_ua/4:mmi_chg->pd_ua/2,
				pdata->charging_voltage_limit, is_evt_board_id?select_ua/4:select_ua/2);
			// slave charge
			set_charge_volt_current(slave_charger_ops, mmi_chg->pd_uv, is_evt_board_id?(mmi_chg->pd_ua*3)/4:mmi_chg->pd_ua/2,
				pdata->charging_voltage_limit, is_evt_board_id?((select_ua*3)/4):select_ua/2);
		}

	}
}


static void qc_charge_type_do_charging(struct mmi_charger *mmi_chg, int select_ua)
{
	int vbat = mmi_fg_get_voltage(static_mmi_chg->battery_info_drv);
	int uisoc = mmi_fg_get_capacity(static_mmi_chg->battery_info_drv);

	int current_now = mmi_fg_get_current_now(static_mmi_chg->battery_info_drv);

	struct charger_data *pdata = &mmi_chg->chg_data;

	if((uisoc > CV_STATUS_UISOC) || (vbat >= CV_STATUS_VBAT && (current_now * 1000 <= CV_HIZ_SLAVE_CHG_CURRENT)))
	{

		MMI_DEBUG("qc cv\n");
		// hiz slave charge and set master charge
		mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, true);
		// master charge
		mmi_charger_set_input_curr_lim(master_charger_ops, HVDCP_INPUT_CURRENT);
		mmi_charger_set_chrg_volt(master_charger_ops, pdata->charging_voltage_limit);
		mmi_charger_set_ichrg_curr(master_charger_ops, select_ua);
		// set_charge_volt_current(master_charger_ops, mmi_chg->pd_uv, mmi_chg->pd_ua,
		// 		pdata->charging_voltage_limit, select_ua);

	}else if(uisoc >= CV_STATUS_UISOC_SOON && uisoc <= CV_STATUS_UISOC && !is_evt_board_id){
		MMI_DEBUG("qc cv soon\n");
		mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, false);
		set_charge_volt_current(master_charger_ops, mmi_chg->pd_uv, (mmi_chg->pd_ua*3)/4,
				pdata->charging_voltage_limit, (select_ua*3)/4);
		set_charge_volt_current(slave_charger_ops, mmi_chg->pd_uv, mmi_chg->pd_ua/4,
				pdata->charging_voltage_limit, select_ua/4);

	} else {
		MMI_DEBUG("qc cc select_ua:%d.\n", select_ua);

		if (select_ua <= CC_HIZ_SLAVE_CHG_CURRENT) {
			// master charge
			set_charge_volt_current(master_charger_ops, HVDCP_VINDPM_VOL, HVDCP_INPUT_CURRENT,
				pdata->charging_voltage_limit, select_ua);
			// disable slave charge
			mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, true);
		} else {
			// enable slave charge
			mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, false);
			// master charge
			set_charge_volt_current(master_charger_ops, HVDCP_VINDPM_VOL, is_evt_board_id?HVDCP_INPUT_CURRENT/4:HVDCP_INPUT_CURRENT/2,
				pdata->charging_voltage_limit, is_evt_board_id?select_ua/4:select_ua/2);
			// slave charge
			set_charge_volt_current(slave_charger_ops, HVDCP_VINDPM_VOL, is_evt_board_id?(HVDCP_INPUT_CURRENT*3)/4:HVDCP_INPUT_CURRENT/2,
				pdata->charging_voltage_limit, is_evt_board_id?(select_ua*3)/4:select_ua/2);
		}

	}
}

static int check_qc_status(struct mmi_charger *mmi_chg)
{
	if( (!mmi_chg->is_pd_status) &&
		mmi_chg->vbus_vol > HVDCP_MIN_VOL ) {
		mmi_chg->is_qc20_status = true;
		mmi_chg->max_voltage = 9000000;
		mmi_chg->max_current = 2000000;
		power_supply_changed(mmi_chg->mmi_usb_psy);
	} else {
		mmi_chg->is_qc20_status = false;
	}
	return 0;
}


static void mmi_set_basic_charging_type_data(struct mmi_charger *mmi_chg)
{
	struct charger_data *pdata = &mmi_chg->chg_data;
	union power_supply_propval value;
	int rc;

	check_qc_status(mmi_chg);


	if(IS_ERR(mmi_chg->mmi_usb_psy)){
		return;
	}
	rc = power_supply_get_property(mmi_chg->mmi_usb_psy,
		POWER_SUPPLY_PROP_TX_ADAPTER, &value);
	if (rc < 0) {
		MMI_DEBUG("Failed to get charge type, rc=%d\n", rc);
		return;
	}
	switch(value.intval){

		case POWER_SUPPLY_TYPE_USB:
			mmi_chg->max_current = 500000;
			mmi_chg->max_voltage = 5000000;
			pdata->charging_current_limit = 500000;
			break;

		case POWER_SUPPLY_TYPE_USB_CDP:
			mmi_chg->max_current = 1500000;
			mmi_chg->max_voltage = 5000000;
			pdata->charging_current_limit = 1500000;
			break;
		case POWER_SUPPLY_TYPE_USB_DCP:
			mmi_chg->max_current = 1500000;
			mmi_chg->max_voltage = 5000000;
			pdata->charging_current_limit = 2000000;

			if( mmi_chg->chg_ic_info == SGM41542_CHG_IC &&
				!mmi_chg->is_qc20_status &&
				!mmi_chg->is_pd_status &&
				g_check_qc_count == QC_DETECT_TURE) {
				schedule_delayed_work(&mmi_chg->qc2_detect_delayed_work, HZ);
			}
			g_check_qc_count = QC_DETECT_FALSE;

			break;
		case POWER_SUPPLY_TYPE_USB_FLOAT:
			mmi_chg->max_current = 1000000;
			mmi_chg->max_voltage = 5000000;
			pdata->charging_current_limit = 1000000;

			if(bc12_rerun_status) {
				bc12_rerun_status = false;
				mmi_charger_set_rerun_apsd(master_charger_ops);
				if(mmi_chg->chg_ic_info == SGM41542_CHG_IC){
					schedule_delayed_work(&mmi_chg->charge_detect_delayed_work, 100);
				}
			}

			break;
		case POWER_SUPPLY_TYPE_USB_HVDCP:
			mmi_chg->max_current = 2000000;
			mmi_chg->max_voltage = 9000000;
			pdata->charging_current_limit = 2000000;
			break;
		case POWER_SUPPLY_TYPE_UNKNOWN:
		default:
			pdata->charging_current_limit = 500000;
			mmi_chg->max_current = 500000;
			mmi_chg->max_voltage = 5000000;
			break;

	}
	if(mmi_chg->is_pd_status){
		value.intval = POWER_SUPPLY_TYPE_USB_PD;
	}else if(mmi_chg->is_qc20_status){
		value.intval = POWER_SUPPLY_TYPE_USB_HVDCP;
	}else if(mmi_chg->is_qc30_status){
		value.intval= POWER_SUPPLY_TYPE_USB_HVDCP_3;
	}
	mmi_chg->charge_type = value.intval;
	MMI_DEBUG("%d\n",value.intval);
}


static int do_charging_update(struct mmi_charger *mmi_chg)
{
	int select_ua;
	struct charger_data *pdata = &mmi_chg->chg_data;

#ifdef HQ_NON_GKI
	int charging_off = 0;
	static int last_temp = 20;
	static int temp_change_flag = 0;
	static int sdm_temp = 20;
#endif


	// DETECT CHARGER IS CHARGING DONE
	if(mmi_charger_get_is_charging_done(master_charger_ops)){
		MMI_DEBUG("charging done");
	}

	// DETECT CHARGE TYPE

	if(!mmi_chg->is_pd_status){
 		mmi_set_basic_charging_type_data(mmi_chg);
 	}


	//JEITA
	do_sw_jeita_state_machine(pdata);


#ifdef HQ_NON_GKI
	sdm_temp = mmi_fg_get_sdm_skin_temp(mmi_chg->battery_info_drv);
	if((sdm_temp > 44000) && (sdm_temp > last_temp) && (temp_change_flag == 0)){
		temp_change_flag = 1;
		is_poweroff_charging_mode(&charging_off);
		if(charging_off == 1){
			mmi_chg->system_temp_level = 2;
		}
	}
	if((sdm_temp < 42000) && (sdm_temp < last_temp) && (temp_change_flag == 1)){
		temp_change_flag = 0;
		is_poweroff_charging_mode(&charging_off);
		if(charging_off == 1){
			mmi_chg->system_temp_level = 0;
		}
	}
	last_temp = sdm_temp;
#endif


	//THEAMAL
	do_thermal_state_machine(mmi_chg);
	MMI_DEBUG("[charging_current_limit:%d][jeita_current_limit:%d][thermal_charging_current_limit:%d]\n",
		pdata->charging_current_limit,pdata->jeita_current_limit,pdata->thermal_charging_current_limit);

	//SELECT CHARGE CURRENT & VOLTAGE
	if(mmi_chg->is_pd_status || mmi_chg->is_qc20_status){
		select_ua = MIN_CHG_CURR_SEL_TWO(pdata->jeita_current_limit, pdata->thermal_charging_current_limit);
	}else{
		select_ua = MIN_CHG_CURR_SEL_THREE(pdata->charging_current_limit,
			pdata->jeita_current_limit,pdata->thermal_charging_current_limit);
	}

	if(mmi_chg->is_can_charging){

		if(mmi_chg->charging_node_status){
			mmi_charger_set_enable_charger(master_charger_ops);
		}

		/*pd charge type*/
		if(mmi_chg->is_pd_status){

			pd_charge_type_do_charging(mmi_chg, select_ua);

		}else if(mmi_chg->is_qc20_status) {
		//qc status
			qc_charge_type_do_charging(mmi_chg, select_ua);
		/*others charge type*/
		}else{
			// hiz slave charge and set master charge
			mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, true);
			// master charge


			if(mmi_chg->charge_type == POWER_SUPPLY_TYPE_USB && mmi_chg->chg_ic_info == SC89890H_CHG_IC) {
					set_charge_volt_current(master_charger_ops, POWER_VOL_LIMIT_MIN, pdata->charging_current_limit,
						pdata->charging_voltage_limit, SC_USB_CHG_CURRENT);
			} else {
				set_charge_volt_current(master_charger_ops, POWER_VOL_LIMIT_MIN, pdata->charging_current_limit,
						pdata->charging_voltage_limit, pdata->charging_current_limit);
			}


		}
	}
	/*can not charge for some reasons*/
	else{
		//disable charging
		mmi_charger_set_disable_charger(master_charger_ops);
		mmi_charger_set_disable_charger(slave_charger_ops);
	}

	MMI_DEBUG("[SELECT][V:%d][I:%d][PD:%d][HVDCP:%d][VBUS:%dmv]\n",
		pdata->charging_voltage_limit, select_ua, mmi_chg->is_pd_status, mmi_chg->is_qc20_status,mmi_chg->vbus_vol);


	return 0;
}

static void charger_monitor_work_func(struct mmi_charger *mmi_chg)
{

	static int retry = 0;
	int fg_read_vbat = mmi_fg_get_voltage(mmi_chg->battery_info_drv);

	static bool print_register = false;
	mmi_charger_get_charger_state(master_charger_ops);

	if(mmi_chg->mmi_usb_psy != NULL)
		power_supply_changed(mmi_chg->mmi_usb_psy);

	if(mmi_charger_get_online(master_charger_ops, NON_REAL_TIME) && print_register){
		//Dump register
		mmi_charging_info_get_chg_ic_register(master_charger_ops);
		mmi_charger_get_charger_state(slave_charger_ops);
		// mmi_charging_info_get_chg_ic_register(slave_charger_ops);
	}

	print_register = !print_register;

#if 0
	MMI_DEBUG("[BATTERY][Online:%d][Vbat:%d][T:%d][uisoc:%d][type:%d][VBUS:%dmv]\n",
		mmi_fg_get_present(mmi_chg->battery_info_drv),
		mmi_fg_get_voltage(mmi_chg->battery_info_drv),
		mmi_chg->battery_temp,
		mmi_fg_get_capacity(mmi_chg->battery_info_drv),
		mmi_charger_get_type(master_charger_ops),
		mmi_chg->vbus_vol);
#endif


	if((fg_read_vbat < 3150000) && (fg_read_vbat > 2800000)){
  		pr_err("************vbat is below 3.15v, the system will power off soon !!! vbat = %d **********\n", fg_read_vbat);
  		if(retry >= 2){
                	kernel_power_off();
                }
  		retry++;
	}else{
		retry = 0;
	}


}

static int charger_routine_thread(void *arg)
{
	bool charger_online;
	bool vbus_good;
	uint8_t charging_enabled;
	struct mmi_charger *mmi_chg = arg;
	if(mmi_chg == NULL){
		return -EINVAL;
	}

	while(1) {
		wait_event(mmi_chg->wait_que,
			(mmi_chg->charger_thread_timeout == true));
		mmi_chg->charger_thread_timeout = false;

		charger_monitor_work_func(mmi_chg);
		mmi_get_usb_vbus(&mmi_chg->vbus_vol);
		charger_online = mmi_charger_get_online(master_charger_ops, REAL_TIME);

		vbus_good = mmi_charger_get_vbus_gd(master_charger_ops, REAL_TIME);

		charging_enabled = mmi_charger_get_charging_enabled(master_charger_ops);
		mmi_chg->battery_temp = mmi_fg_get_temp(static_mmi_chg->battery_info_drv)/10;

		if (charger_online) {
			//core
			do_charging_update(mmi_chg);
		}

		if(vbus_good || mmi_chg->is_suspend == false){
			mmi_charger_start_timer(mmi_chg, CHARGING_INTERVAL);
		}

	}
}



void mmi_setup_pd_charger_up_input_voltage_current(void)
{
	if(fg_ops == NULL || slave_charger_ops == NULL || master_charger_ops == NULL ||
		static_mmi_chg->mmi_usb_psy == NULL){
		MMI_DEBUG("no device\n");
		return;
	}


	if (static_mmi_chg->can_set_pdcharger_one_time){
		static_mmi_chg->can_set_pdcharger_one_time = false;
		static_mmi_chg->phone_pd_status = false;
		if (static_mmi_chg->mmi_setup_charger_powercap_from_pd){
			static_mmi_chg->mmi_setup_charger_powercap_from_pd(PD_POWER_LIMIT);
		}
		static_mmi_chg->max_voltage = 1670000;
		static_mmi_chg->max_current = 12000000;
		if(static_mmi_chg->mmi_usb_psy)
			power_supply_changed(static_mmi_chg->mmi_usb_psy);
	}


}
EXPORT_SYMBOL(mmi_setup_pd_charger_up_input_voltage_current);



static void _wake_up_charger(struct mmi_charger *mmi_chg)
{
	if (mmi_chg == NULL)
		return;

	mmi_chg->charger_thread_timeout = true;
	wake_up(&mmi_chg->wait_que);
}

static enum alarmtimer_restart
	mmi_charger_alarm_timer_func(struct alarm *alarm, ktime_t now)
{
	struct mmi_charger *mmi_chg =
	container_of(alarm, struct mmi_charger, charger_timer);

	MMI_DEBUG("wake_up_charger\n");
	_wake_up_charger(mmi_chg);

	return ALARMTIMER_NORESTART;
}

static inline void get_monotonic_boottime(struct timespec *ts)
{
    *ts = ktime_to_timespec(ktime_get_boottime());
}

struct timespec timespec_add(struct timespec ts, unsigned long long ns)
{
	ts.tv_nsec += ns;
	while (ts.tv_nsec >= NSEC_PER_SEC) {
		ts.tv_nsec -= NSEC_PER_SEC;
		ts.tv_sec++;
	}
	return ts;
}

static void mmi_charger_start_timer(struct mmi_charger *mmi_chg, unsigned long delay_to_start)
{
	struct timespec time_now;
	ktime_t ktime;
	int ret = 0;

	/* If the timer was already set, cancel it */
	ret = hrtimer_try_to_cancel(&mmi_chg->charger_timer.timer);
	if (ret < 0) {
		MMI_DEBUG("callback was running, skip timer\n");
		return;
	}

	get_monotonic_boottime(&time_now);
	mmi_chg->endtime = timespec_add(time_now, delay_to_start);
	ktime = ktime_set(mmi_chg->endtime.tv_sec, mmi_chg->endtime.tv_nsec);

	MMI_DEBUG("alarm timer start:%d, %ld %ld\n",ret,
		mmi_chg->endtime.tv_sec, mmi_chg->endtime.tv_nsec);
	alarm_start(&mmi_chg->charger_timer, ktime);
}

static void mmi_charger_init_timer(struct mmi_charger *mmi_chg)
{
	alarm_init(&mmi_chg->charger_timer, ALARM_BOOTTIME,
			mmi_charger_alarm_timer_func);

	mmi_charger_start_timer(mmi_chg, INIT_CHARGING_INTERVAL);

}

static void charger_detect_work_func(struct work_struct *work)
{
	struct delayed_work *charge_detect_delayed_work = NULL;
	struct mmi_charger * mmi_chg = NULL;
	struct charger_data *pdata = NULL;
	// int vol_in_limit = POWER_VOL_LIMIT_MIN;

	static int charge_type = 0;
	static int vbus_gd = 0;
	static int pg_state = 0;
	bool pre_vbus_state = false;
	bool pre_pg_state = false;
	int pre_chg_type = 0;
	int ret;



	charge_detect_delayed_work = container_of(work, struct delayed_work, work);
	if(charge_detect_delayed_work == NULL) {
		MMI_DEBUG("Cann't get charge_detect_delayed_work\n");
		goto err;
	}
        mmi_chg = container_of(charge_detect_delayed_work, struct mmi_charger, charge_detect_delayed_work);
	if(mmi_chg == NULL) {
		MMI_DEBUG("Cann't get mmi_chg\n");
		goto err;
	}
	pdata = &mmi_chg->chg_data;

	if (!mmi_chg->charger_wakelock->active)
		__pm_stay_awake(mmi_chg->charger_wakelock);

	MMI_DEBUG("in irq\n");

	pre_vbus_state = vbus_gd;
	vbus_gd = mmi_charger_get_vbus_gd(master_charger_ops, REAL_TIME);
	pre_pg_state = pg_state;
	pg_state = mmi_charger_get_online(master_charger_ops, REAL_TIME);

	if(!pre_vbus_state && vbus_gd) {
		charge_type = 0;
		usb_state = true;

#ifdef HQ_NON_GKI
		call_sar_notifiers(USB_INSERT_EVENT, "usb_insert_in");
#endif

		mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, true);
		mmi_charger_start_timer(mmi_chg, INIT_CHARGING_INTERVAL);

		mmi_charger_set_chrg_volt(master_charger_ops, CV_VBAT_MAX);

		MMI_DEBUG("usb insert\n");
	}else if(pre_vbus_state && !vbus_gd){
		MMI_DEBUG("usb remove\n");

		hvdcp_enable_status = false;

		mmi_chg->can_set_pdcharger_one_time = true;

		bc12_rerun_status = true;

		mmi_chg->is_qc20_status = false;
		mmi_chg->is_qc30_status = false;
		mmi_chg->phone_pd_status = false;
		mmi_chg->max_current = 0;
		mmi_chg->max_voltage = 0;
		usb_state = false;
		mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, true);
		mmi_charger_set_disable_charger(master_charger_ops);
		if(mmi_chg->chg_ic_info == SC89890H_CHG_IC)
			mmi_charger_set_hvdcp_en(master_charger_ops, false);
		goto err;
	}


	if(vbus_gd){
		mmi_charger_set_enable_charger(master_charger_ops);
		ret = mmi_charger_get_charger_state(master_charger_ops);
		pre_chg_type = charge_type;
		charge_type = mmi_charger_get_type(master_charger_ops);
	}else{
		goto err;
	}



	if(mmi_charger_get_online(master_charger_ops, NON_REAL_TIME)){
		if (!pre_pg_state){
			MMI_DEBUG("pre type = %d, now type = %d", pre_chg_type, charge_type);
			if (pre_chg_type != POWER_SUPPLY_TYPE_USB_DCP &&
					charge_type == POWER_SUPPLY_TYPE_USB_DCP &&
						mmi_chg->chg_ic_info == SC89890H_CHG_IC &&
							!mmi_chg->is_pd_status) {
				MMI_DEBUG("rerun\n");

				mmi_chg->max_current = 1500000;
				mmi_chg->max_voltage = 5000000;

				hvdcp_enable_status = true;


				mmi_charger_set_hvdcp_en(master_charger_ops, true);
				mmi_charger_set_rerun_apsd(master_charger_ops);
				power_supply_changed(mmi_chg->mmi_usb_psy);
				return;
			}
		}
	}else {
		MMI_DEBUG("bc12 not done interrupt\n");
		goto err;
	}

	if(mmi_chg->is_pd_status){
		MMI_DEBUG("charger type: PD2.0\n");
		pdata->charging_current_limit = mmi_chg->pd_ua/4;
		mmi_chg->max_current = mmi_chg->pd_ua;
		mmi_chg->max_voltage = mmi_chg->pd_uv;
	}else if(mmi_chg->is_qc20_status){
		mmi_chg->max_current = 2000000;
		mmi_chg->max_voltage = 9000000;
		pdata->charging_current_limit = mmi_chg->max_current/4;
	}else{
		switch(charge_type) {
			case POWER_SUPPLY_TYPE_USB:
				MMI_DEBUG("charger type: SDP\n");
				pdata->charging_current_limit = 500000;
				mmi_chg->max_current = 500000;
				mmi_chg->max_voltage = 5000000;
				break;

			case POWER_SUPPLY_TYPE_USB_HVDCP:
				MMI_DEBUG("charger type: HVDCP\n");
				pdata->charging_current_limit = MASTER_CHG_INPUT_CURRENT;
				mmi_chg->max_current = 2000000;
				mmi_chg->max_voltage = 9000000;
				if(mmi_chg->chg_ic_info == SC89890H_CHG_IC &&
					!mmi_chg->is_pd_status){
					mmi_chg->is_qc20_status = true;
					mmi_charger_enable_qc20_hvdcp_9v(master_charger_ops);
				}
				break;

			case POWER_SUPPLY_TYPE_USB_CDP:
				MMI_DEBUG("charger type: CDP\n");
				pdata->charging_current_limit = 1500000;
				mmi_chg->max_current = 1500000;
				mmi_chg->max_voltage = 5000000;
				break;

			case POWER_SUPPLY_TYPE_USB_DCP:
				MMI_DEBUG("charger type: DCP\n");
				pdata->charging_current_limit = 2000000;
				mmi_chg->max_current = 1500000;
				mmi_chg->max_voltage = 5000000;
				power_supply_changed(mmi_chg->mmi_usb_psy);


				if(g_check_qc_count != QC_DETECT_ERROR)
					g_check_qc_count = QC_DETECT_TURE;


				break;

			case POWER_SUPPLY_TYPE_UNKNOWN:
				MMI_DEBUG("charger type: NON_STANDARD\n");
				pdata->charging_current_limit = 1000000;
				mmi_chg->max_current = 1000000;
				mmi_chg->max_voltage = 5000000;

				if(bc12_rerun_status) {
					bc12_rerun_status = false;
					mmi_charger_set_rerun_apsd(master_charger_ops);
					if(mmi_chg->chg_ic_info == SGM41542_CHG_IC){
						schedule_delayed_work(&mmi_chg->charge_detect_delayed_work, 100);
					}
				}

				break;

			default:
				MMI_DEBUG("charger type: default\n");
				return;
		}
	}

	//set charge parameters
	MMI_DEBUG("Update: curr_in_limit = %d\n", pdata->charging_current_limit);
	mmi_charger_set_input_curr_lim(master_charger_ops, pdata->charging_current_limit);
	ret = mmi_charger_get_status(master_charger_ops);
	MMI_DEBUG("irq status end %d\n",ret);

	mmi_charger_do_power_supply_changed();


	mmi_charging_info_get_chg_ic_register(master_charger_ops);


	return;
err:

	mmi_charger_get_charger_state(master_charger_ops);


	mmi_chg->is_qc20_status = false;
	mmi_chg->is_qc30_status = false;

	power_supply_changed(mmi_chg->mmi_usb_psy);
	if (mmi_chg->charger_wakelock->active)
		__pm_relax(mmi_chg->charger_wakelock);
	dev_err(mmi_chg->dev, "%s: Relax wakelock\n", __func__);
	return;
}

static irqreturn_t hq_charger_irq_handler_thread(int irq, void *private)
{
	struct mmi_charger *mmi_chg = private;

	schedule_delayed_work(&mmi_chg->charge_detect_delayed_work, usb_state?0:80);

	return IRQ_HANDLED;
}


static int hq_get_ic_num(struct charging_info_ops *ops)
{
	if(strstr(ops->charging_info_name, "sgm")){
		return SGM41542_CHG_IC;
	}else if(strstr(ops->charging_info_name, "sc")){
		return SC89890H_CHG_IC;
	}
	return -EINVAL;
}



static int mmi_charger_probe(struct platform_device *pdev)
{
	struct mmi_charger *mmi_chg;
	char *name;
	int ret;

	MMI_DEBUG("start...\n");
	mmi_chg = devm_kzalloc(&pdev->dev, sizeof(*mmi_chg), GFP_KERNEL);
	if (!mmi_chg)
		return -ENOMEM;
	mmi_chg->dev = &pdev->dev;

	static_mmi_chg = mmi_chg;
	mmi_chg->typec_cc_orientation = 2;
	mmi_chg->is_qc20_status = false;
	mmi_chg->is_qc30_status = false;
	mmi_chg->is_pd_status = false;
	mmi_chg->charge_type = POWER_SUPPLY_TYPE_UNKNOWN;

	mmi_chg->phone_pd_status = false;
	mmi_chg->charging_node_status = true;


	mmi_chg->can_set_pdcharger_one_time = true;


	mmi_chg->is_suspend = false;

	charger_load_status = 0;
	battery_load_status = 0;
	mmi_chg->usb_model_name = "HUSB311\0";

	mmi_chg->master_charger_psy = power_supply_get_by_name("primary-charger");
	if(IS_ERR_OR_NULL(mmi_chg->master_charger_psy)) {
		return -EPROBE_DEFER;
	}

	mmi_chg->slave_charger_psy = power_supply_get_by_name("minor-charger");
	if(IS_ERR_OR_NULL(mmi_chg->slave_charger_psy)) {
		return -EPROBE_DEFER;
	}

	mmi_chg->fg_psy = power_supply_get_by_name("coulombmeter");
	if(IS_ERR_OR_NULL(mmi_chg->fg_psy)) {
		return -EPROBE_DEFER;
	}

	master_charger_ops = power_supply_get_drvdata(mmi_chg->master_charger_psy);
	if(IS_ERR_OR_NULL(master_charger_ops)){
		MMI_DEBUG("master charger not set drv data\n");
		return -ENODATA;
	}

	slave_charger_ops = power_supply_get_drvdata(mmi_chg->slave_charger_psy);
	if(IS_ERR_OR_NULL(slave_charger_ops)){
		MMI_DEBUG("slave charger not set drv data\n");
		return -ENODATA;
	}

	fg_ops = power_supply_get_drvdata(mmi_chg->fg_psy);
	if(IS_ERR_OR_NULL(fg_ops)){
		MMI_DEBUG("fg not set drv data\n");
		return -ENODATA;
	}

	mmi_chg->master_charging_info_drv = master_charger_ops;
	mmi_chg->slave_charging_info_drv = slave_charger_ops;
	mmi_chg->battery_info_drv = fg_ops;

 	ret = mmi_parse_dt_misc(mmi_chg);

	ret = mmi_charger_extcon_init(mmi_chg);
	if (ret) {
		dev_err(&pdev->dev, "Cannot initialize the extcon.\n");
		return ret;
	}
	INIT_WORK(&mmi_chg->init_work, mmi_chg_init_work);

	INIT_DELAYED_WORK(&mmi_chg->demo_mode_monitor_work, charger_demo_mode_monitor_work);


	//qc2 detect work for sgm ic
	INIT_DELAYED_WORK(&mmi_chg->qc2_detect_delayed_work, qc2_detect_delayed_work_func);


	INIT_DELAYED_WORK(&mmi_chg->charge_detect_delayed_work, charger_detect_work_func);
	init_waitqueue_head(&mmi_chg->wait_que);

	mutex_init(&mmi_chg->fastcharge_status_lock);
	mutex_init(&mmi_chg->charger_lock);
	mutex_init(&mmi_chg->pd_lock);
	spin_lock_init(&mmi_chg->slock);


	name = devm_kasprintf(mmi_chg->dev, GFP_KERNEL, "%s",
		"main charger suspend wakelock");
	mmi_chg->charger_wakelock = wakeup_source_register(NULL, name);

	regualator_ops_for_charger(true);

 	mmi_parse_dt_adc_channels(mmi_chg);


	mmi_chg->chg_ic_info = hq_get_ic_num(master_charger_ops);
	if(mmi_chg->chg_ic_info < 0){
		return -ENODEV;
	}

	ret = mmi_charger_power_supply_init(mmi_chg, mmi_chg->dev);
	if (ret) {
		MMI_DEBUG("failed to register battery: %d\n",ret);
		return ret;
	}

	ret = mmi_chg_create_attrs(&mmi_chg->mmi_chg_psy->dev);
	if (ret) {
		MMI_DEBUG("Failed to create_attrs\n");
	}

	ret = mmi_batt_power_supply_init(mmi_chg, mmi_chg->dev);
	if (ret) {
		MMI_DEBUG("failed to register battery: %d\n",ret);
		return ret;
	}

	ret = mmi_bat_create_attrs(&mmi_chg->mmi_bat_psy->dev);
	if (ret) {
		MMI_DEBUG("Failed to create_attrs\n");
		return ret;
	}

	ret = mmi_usb_power_supply_init(mmi_chg, mmi_chg->dev);
	if (ret) {
		MMI_DEBUG("failed to register battery: %d\n",ret);
		return ret;
	}

	ret = mmi_usb_create_attrs(&mmi_chg->mmi_usb_psy->dev);
	if (ret) {
		MMI_DEBUG("Failed to create_attrs\n");
		return ret;
	}
#ifdef HQ_NON_GKI
	MMI_DEBUG("borad_name = %s\n",strstr(saved_command_line, "androidboot.pcbaverinfo"));
	if(!!strstr(saved_command_line, "androidboot.pcbaverinfo=EV")){
		is_evt_board_id = true;
	}
#endif
	MMI_DEBUG("version:%s\n", HUAQIN_CHARGE_DRV_VERSION);

	schedule_delayed_work(&mmi_chg->demo_mode_monitor_work,msecs_to_jiffies(DEMO_MODE_WORK_RECHECK_DELAY_30S*2));


	kthread_run(charger_routine_thread, mmi_chg, "charger_thread");
	if (mmi_chg->irq) {
		ret = devm_request_threaded_irq(&pdev->dev, mmi_chg->irq, NULL,
						hq_charger_irq_handler_thread,
						IRQF_TRIGGER_FALLING |
						IRQF_ONESHOT,
						dev_name(mmi_chg->dev), mmi_chg);
		if (ret)
			return ret;
		enable_irq_wake(mmi_chg->irq);
	}
	schedule_work(&mmi_chg->init_work);
	mmi_charger_init_timer(mmi_chg);

	MMI_DEBUG("success...\n");
	return 0;
}

static int mmi_charger_remove(struct platform_device *pdev)
{
	cancel_delayed_work_sync(&static_mmi_chg->charger_routine_work);

	flush_scheduled_work();

	cancel_work_sync(&static_mmi_chg->init_work);

	cancel_delayed_work_sync(&static_mmi_chg->demo_mode_monitor_work);

	flush_scheduled_work();

	power_supply_unregister(static_mmi_chg->mmi_chg_psy);

	power_supply_unregister(static_mmi_chg->mmi_usb_psy);

	power_supply_unregister(static_mmi_chg->mmi_bat_psy);

	mutex_destroy(&static_mmi_chg->charger_lock);

	mutex_destroy(&static_mmi_chg->pd_lock);

	mutex_destroy(&static_mmi_chg->fastcharge_status_lock);

	return 0;
}

static const struct of_device_id mmi_charger_of_match[] = {
	{ .compatible = "hq,mmi-battery" },
	{ }
};
MODULE_DEVICE_TABLE(of, mmi_charger_of_match);

#ifdef CONFIG_PM
static int usb_regulator_suspend(struct platform_device *mmi_dev, pm_message_t state)
{

	static_mmi_chg->is_suspend = true;

	if(!usb_state)
		regualator_ops_for_charger(false);
	return 0;
}

static int usb_regulator_resume(struct platform_device *mmi_dev)
{

	static_mmi_chg->is_suspend = false;

	regualator_ops_for_charger(true);
	if((static_mmi_chg!= NULL) && (master_charger_ops!=NULL)
	  && !static_mmi_chg->is_pd_status && !static_mmi_chg->is_qc20_status)
		mmi_charger_set_rerun_apsd(master_charger_ops);
	return 0;
}
#endif
static struct platform_driver mmi_charger_driver = {
	.driver = {
		.name = "charger",
		.of_match_table = of_match_ptr(mmi_charger_of_match),
	},
#ifdef CONFIG_PM
	.suspend  = usb_regulator_suspend,
	.resume   = usb_regulator_resume,
#endif
	.probe = mmi_charger_probe,
	.remove = mmi_charger_remove,
};


static int __init mmi_charger_init(void)
{
	return platform_driver_register(&mmi_charger_driver);
}

static void __exit mmi_charger_exit(void)
{
	platform_driver_unregister(&mmi_charger_driver);
}

late_initcall(mmi_charger_init);
module_exit(mmi_charger_exit);

MODULE_AUTHOR("Huaqin Driver Team");
MODULE_DESCRIPTION("Mmi charger driver");
MODULE_LICENSE("GPL");
MODULE_IMPORT_NS(VFS_internal_I_am_really_a_filesystem_and_am_NOT_a_driver);
