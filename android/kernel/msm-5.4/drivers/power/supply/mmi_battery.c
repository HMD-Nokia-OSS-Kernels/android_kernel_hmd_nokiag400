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

#include <linux/extcon-provider.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/usb/typec.h>
#include <linux/version.h>
#include <linux/of_gpio.h>
#include <linux/gpio.h>
#include <linux/regulator/consumer.h>
#include <linux/of_platform.h>
#include <linux/workqueue.h>
#include <linux/iio/consumer.h>
#include "mmi_battery.h"

static struct mmi_battery *static_mmi_bat;
int mmi_get_batt_id_ohm(unsigned int *batt_id_ohm);
static struct battery_info_ops *battery_info_drv;
static struct battery_info_ops battery_info_drv_list[BATTERY_DRV_MAX_COUNT];	/*0*/
int battery_load_status;
int charger_load_status; // /1 sgm/  /2 sc/

struct mmi_battery {
	struct device *dev;
//	struct workqueue_struct *cwfg_workqueue;
//	struct delayed_work battery_delay_work;
	struct power_supply *mmi_bat_psy;

	struct iio_channel *pmk8350_batt_id;
	int batt_id_ohm;

	struct mutex fg_lock;

};

enum {
        RESISTANCE_ID = 0,
		BATTERY_TYPE,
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
		if(80000< value< 110000)
		{
			i += scnprintf(buf, PAGE_SIZE, "%s\n", "HQ610_QN6170A_ALT_4900mAH_averaged");
			pr_err("BATTERY_TYPE %s i= %d\n", buf,i);
		}
		else if(20000< value< 50000)
		{
			i += scnprintf(buf, PAGE_SIZE, "%s\n", "HQ610_QN6170A_FH_4900mAH_averaged");
			pr_err("BATTERY_TYPE %s i= %d\n", buf,i);
		}
		break;
	default:
		return -EINVAL;
	}
	return i;
}

ssize_t bat_store_attrs(struct device *dev, struct device_attribute *attr, const char *buf, size_t count)
{
	struct power_supply *psy = dev_get_drvdata(dev);
	struct mmi_battery *mmi_bat = power_supply_get_drvdata(psy);
	const ptrdiff_t offset = attr - bat_attrs;
	int ret = 0;
	u32 store_value;

	if (mmi_bat == NULL) {
		pr_err("%s: sgm is NULL \n", __func__);
		return -ENODEV;
	}

	if (buf == NULL || kstrtouint(buf, 10, &store_value)) {
		return -ENXIO;
	}

	printk("store_value = %d \n", __func__, store_value);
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

static int mmi_battery_set_property(struct power_supply *psy,
				enum power_supply_property psp,
				const union power_supply_propval *val)
{
	int ret = 0;
	struct mmi_battery *mmi_bat;
	mmi_bat = power_supply_get_drvdata(psy);

	switch(psp) {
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
//	struct mmi_battery *mmi_bat = power_supply_get_drvdata(psy); 

	if(battery_info_drv == NULL)
	{
		printk("%s battery_info_drv is NULL\n",__func__);
		return -ENODATA;
	}


	switch (psp) {
	case POWER_SUPPLY_PROP_CYCLE_COUNT:
		val->intval = battery_info_drv->battery_info_cycle_count();
		break;
	case POWER_SUPPLY_PROP_CAPACITY:
		val->intval = battery_info_drv->battery_info_capacity();
		break;
	case POWER_SUPPLY_PROP_HEALTH:
		val->intval = battery_info_drv->battery_info_health();
		break;
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = battery_info_drv->battery_info_present();
		break;  
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = battery_info_drv->battery_info_voltage();
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = battery_info_drv->battery_info_current_now();
		break;
	case POWER_SUPPLY_PROP_TECHNOLOGY:
		val->intval = POWER_SUPPLY_TECHNOLOGY_LION;
		break;
	case POWER_SUPPLY_PROP_TEMP:
		val->intval = battery_info_drv->battery_info_temp();
		break;
	case POWER_SUPPLY_PROP_CHARGE_FULL: 
		val->intval = CHARGE_FULL;
		break;
	case POWER_SUPPLY_PROP_STATUS:
		val->intval = battery_info_drv->battery_info_status();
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
//	case POWER_SUPPLY_PROP_CHARGING_ENABLED:
//		break;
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

static int mmi_batt_power_supply_init(struct mmi_battery *mmi_bat,
							struct device *dev)
{
	struct power_supply_config psy_cfg = { .drv_data = mmi_bat,
						.of_node = dev->of_node, };

	mmi_bat->mmi_bat_psy = devm_power_supply_register(mmi_bat->dev,
						 &mmi_batt_power_supply_desc,
						 &psy_cfg);
	if (IS_ERR(mmi_bat->mmi_bat_psy))
		return -EINVAL;

	return 0;
}

/*   add get usb_conn_therm end */
int mmi_get_iio_channel(struct mmi_battery *mmi_bat, const char *propname,
					struct iio_channel **chan)
{
	int ret = 0;

	printk("of_node = %s\n", mmi_bat->dev->of_node->name);

	ret = of_property_match_string(mmi_bat->dev->of_node,
					"io-channel-names", propname);
	if (ret < 0) {
		pr_err("mmi_bat: %s: iio chan pase dtsi error  ret = %d\n", __func__, ret);
		return ret;
	}
	*chan = iio_channel_get(mmi_bat->dev, propname);
	if (IS_ERR(*chan)) {
		ret = PTR_ERR(*chan);
		if (ret != -EPROBE_DEFER)
			pr_err("mmi_bat: %s: %s channel unavailable, %d\n", __func__, propname, ret);
		*chan = NULL;
	}
	return ret;
}

/* add adc begin */
int mmi_parse_dt_adc_channels(struct mmi_battery *mmi_bat)
{
	int ret = 0;

	ret = mmi_get_iio_channel(mmi_bat, "pmk8350_batt_id", &mmi_bat->pmk8350_batt_id);
	if (ret < 0) {
		printk("ERROR:Failed to parse adc channel %s;rc = %d\n", "pmk8350_batt_id", ret);
		return ret;
	} else {
		printk("pmk8350_batt_id = %x\n", mmi_bat->pmk8350_batt_id);
	}

	return 0;
}
/* add adc end */

/*  add get batt_id  begin*/
#define BID_RPULL_OHM		100000
#define BID_VREF_MV			1600

int mmi_get_batt_id_ohm(unsigned int *batt_id_ohm)
{
	int ret, batt_id_mv;
	static int batt_id_adc;
	int64_t denom;
	struct mmi_battery *mmi_bat = static_mmi_bat;

	if (mmi_bat == NULL || mmi_bat->pmk8350_batt_id == NULL) {

		pr_err("mmi_bat: %s: static mmi_bat fail | mmi_bat->pmk8350_batt_id is NULL", __func__);

		return -EINVAL;
	}

	/* Read battery-id */
	ret = iio_read_channel_processed(mmi_bat->pmk8350_batt_id, &batt_id_mv);
	if (ret < 0) {
		pr_err("mmi_bat: %s: Failed to read BATT_ID over ADC, ret=%d\n", __func__, ret);
		return ret;
	}
	printk("read batt_id_mv =%d\n", batt_id_mv);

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

static int mmi_battery_probe(struct platform_device *pdev)
{
	int ret = 0,i;
	struct mmi_battery *mmi_bat = NULL;

	mmi_bat = devm_kzalloc(&pdev->dev, sizeof(*mmi_bat), GFP_KERNEL);
	if (!mmi_bat)
		return -ENOMEM;

	mmi_bat->dev = &pdev->dev;

	static_mmi_bat = mmi_bat;


	mutex_init(&mmi_bat->fg_lock);
	ret = mmi_batt_power_supply_init(mmi_bat, &pdev->dev);
	if (ret) {
		printk("failed to register battery: %d\n",ret);
		return ret;
	}

	ret = mmi_bat_create_attrs(&mmi_bat->mmi_bat_psy->dev);
	if (ret) {
		pr_err("mmi_bat: %s : Failed to create_attrs\n", __func__);
		return ret;
	}

	mmi_parse_dt_adc_channels(mmi_bat);

	for (i = 1; i < BATTERY_DRV_MAX_COUNT; i++) {
		/* add battery driver into list */
		printk("battery_info_drv_list[%d].battery_info_name = %s\n", i, battery_info_drv_list[i].battery_info_name);
		if (battery_info_drv_list[i].battery_info_name != NULL) {
			mutex_lock(&mmi_bat->fg_lock);
			battery_info_drv_list[i].battery_info_driver_init();
			if (battery_load_status == 1) {
				printk("%s, load battery driver success battery_info_name=%s\n", __func__,
					  battery_info_drv_list[i].battery_info_name);
				battery_info_drv = &battery_info_drv_list[i];
				break;
			}
			mutex_unlock(&mmi_bat->fg_lock);
		}
	}


	pr_err("mmi_bat: %s : load success\n", __func__);

	return ret;
}

static int mmi_battery_remove(struct platform_device *pdev)
{
	int ret = 0;
	struct mmi_battery *mmi_bat = platform_get_drvdata(pdev);

	if (!mmi_bat)
		return -EINVAL;

	return ret;
}

int battery_driver_add(struct battery_info_ops *battery_driver_info)
{
	int i;

	if (battery_info_drv != NULL) {
		printk("battery driver exist\n");
		return -1;
	}
	/* check parameter */
	if (battery_driver_info == NULL)
		return -1;

	for (i = 1; i < BATTERY_DRV_MAX_COUNT; i++) {
		/* add battery driver into list */
		if (battery_info_drv_list[i].battery_info_name == NULL) {
			battery_info_drv_list[i].battery_info_name =
				battery_driver_info->battery_info_name;
			battery_info_drv_list[i].battery_info_driver_init =
				battery_driver_info->battery_info_driver_init;
			battery_info_drv_list[i].battery_info_current_now =
				battery_driver_info->battery_info_current_now;
			battery_info_drv_list[i].battery_info_cycle_count =
				battery_driver_info->battery_info_cycle_count;
			battery_info_drv_list[i].battery_info_capacity = 
				battery_driver_info->battery_info_capacity;
			battery_info_drv_list[i].battery_info_health =
				battery_driver_info->battery_info_health;
			battery_info_drv_list[i].battery_info_voltage =
				battery_driver_info->battery_info_voltage;
			battery_info_drv_list[i].battery_info_present =
				battery_driver_info->battery_info_present;
			battery_info_drv_list[i].battery_info_temp =
				battery_driver_info->battery_info_temp;
			battery_info_drv_list[i].battery_info_status =
				battery_driver_info->battery_info_status;
			break;
		}
		if (strcmp(battery_info_drv_list[i].battery_info_name,
			battery_driver_info->battery_info_name) == 0)
			return 1;	/* driver exist */
	}

	return 0;
}

static const struct of_device_id mmi_battery_of_match[] = {
	{ .compatible = "hq,mmi-battery" },
	{ }
};
MODULE_DEVICE_TABLE(of, mmi_battery_of_match);

static struct platform_driver mmi_battery_driver = {
	.driver = {
		.name = "mmi_battery",
		.of_match_table = of_match_ptr(mmi_battery_of_match),
	},
	.probe = mmi_battery_probe,
	.remove = mmi_battery_remove,
};

static int __init mmi_battery_init(void)
{
	return platform_driver_register(&mmi_battery_driver);
}

static void __exit mmi_battery_exit(void)
{
	platform_driver_unregister(&mmi_battery_driver);
}

late_initcall_sync(mmi_battery_init);
module_exit(mmi_battery_exit);

MODULE_AUTHOR("Huaqin Driver Team");
MODULE_DESCRIPTION("Mmi battery driver");
MODULE_LICENSE("GPL");


