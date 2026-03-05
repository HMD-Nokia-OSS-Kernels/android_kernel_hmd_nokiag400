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
#include <linux/io.h>

#include "inc/tcpci_typec.h"

#include "../../power/supply/mmi_charger.h"


#include <linux/pm_wakeup.h>

#define RT_PD_MANAGER_VERSION	"0.0.8_G"

#define PROBE_CNT_MAX			500
/* 10ms * 100 = 1000ms = 1s */
#define USB_TYPE_POLLING_INTERVAL	10
#define USB_TYPE_POLLING_CNT_MAX	100

extern int tcpm_inquire_typec_remote_rp_curr(struct tcpc_device *tcpc);
extern bool tcpm_inquire_cc_polarity(struct tcpc_device *tcpc);
extern uint8_t tcpm_inquire_typec_role(struct tcpc_device *tcpc);
extern int tcpm_typec_role_swap(struct tcpc_device *tcpc);
extern int tcpm_typec_change_role(struct tcpc_device *tcpc, uint8_t typec_role);
extern int tcpm_typec_change_role_postpone(struct tcpc_device *tcpc, uint8_t typec_role, bool postpone);
extern struct tcpc_device *tcpc_dev_get_by_name(const char *name);
extern int register_tcp_dev_notifier(struct tcpc_device *tcp_dev,struct notifier_block *nb, uint8_t flags);
extern int unregister_tcp_dev_notifier(struct tcpc_device *tcp_dev,struct notifier_block *nb, uint8_t flags);
extern int tcpm_set_remote_power_cap(struct tcpc_device *tcpc,int mv, int ma);
extern int tcpm_inquire_pd_partner_inform(struct tcpc_device *tcpc, uint32_t *vdos);
extern uint32_t tcpm_inquire_dpm_flags(struct tcpc_device *tcpc);
extern bool tcpc_typec_is_act_as_sink_role(struct tcpc_device *tcpc);
extern int tcpm_dpm_pd_vconn_swap(struct tcpc_device *tcpc,uint8_t role, const struct tcp_dpm_event_cb_data *cb_data);
extern uint8_t tcpm_inquire_pd_vconn_role(struct tcpc_device *tcpc);
extern int tcpm_dpm_pd_power_swap(struct tcpc_device *tcpc,uint8_t role, const struct tcp_dpm_event_cb_data *cb_data);
extern uint8_t tcpm_inquire_pd_power_role(struct tcpc_device *tcpc);
extern int tcpm_dpm_pd_data_swap(struct tcpc_device *tcpc,uint8_t role, const struct tcp_dpm_event_cb_data *cb_data);
extern uint8_t tcpm_inquire_pd_data_role(struct tcpc_device *tcpc);
extern int tcpm_get_remote_power_cap(struct tcpc_device *tcpc,struct tcpm_remote_power_cap *remote_cap);

// extern int mmi_charger_set_pd_power_cap(int select_ua, int select_uv);
// extern void mmi_setup_pd_charger_up_input_voltage_current(void);
// extern void mmi_charger_update_charging_status(void);
// extern void mmi_discharger_and_notcharging(int chg_type_name, bool enable);

enum dr {
	DR_IDLE,
	DR_DEVICE,
	DR_HOST,
	DR_DEVICE_TO_HOST,
	DR_HOST_TO_DEVICE,
	DR_MAX,
};

static const char * const dr_names[DR_MAX] = {
	"Idle", "Device", "Host", "Device to Host", "Host to Device",
};


struct rt_excon_power_supply{
	struct mmi_charger *mmi_chg;
	struct power_supply * psy;
};

struct rt_pd_manager_data {
	struct device *dev;
	struct extcon_dev *extcon;
	struct delayed_work usb_dwork;
	struct tcpc_device *tcpc;
	struct notifier_block pd_nb;
	enum dr usb_dr;
	int usb_type_polling_cnt;
	int sink_mv_new;
	int sink_ma_new;
	int sink_mv_old;
	int sink_ma_old;

    struct wakeup_source otg_wakelock;              // otg lock

	struct power_supply *usb_psy;

	struct typec_capability typec_caps;
	struct typec_port *typec_port;
	struct typec_partner *partner;
	struct typec_partner_desc partner_desc;
	struct usb_pd_identity partner_identity;

	struct delayed_work extcon_delay_work;
	struct rt_excon_power_supply charger_extcon;

	int POWER_SUPPLY_PROP_PD_ACTIVE;
	int POWER_SUPPLY_PROP_PD_VOLTAGE_MIN;
	int POWER_SUPPLY_PROP_PD_VOLTAGE_MAX;
	int POWER_SUPPLY_PROP_PD_CURRENT_MAX;
	int POWER_SUPPLY_PROP_PD_USB_SUSPEND_SUPPORTED;
	int POWER_SUPPLY_PROP_PD_IN_HARD_RESET;
};

// static const unsigned int rpm_extcon_cable[] = {
// 	EXTCON_USB,
// 	EXTCON_USB_HOST,
// 	EXTCON_NONE,
// };

static inline int smblib_get_prop(struct rt_pd_manager_data *rpmd,
				  enum power_supply_property psp,
				  union power_supply_propval *val)
{
	if(!rpmd->usb_psy)
		return 0;
	
	return power_supply_get_property(rpmd->usb_psy, psp, val);
}

static inline int smblib_set_prop(struct rt_pd_manager_data *rpmd,
				  enum power_supply_property psp,
				  const union power_supply_propval *val)
{
	if(!rpmd->usb_psy)
		return 0;
	
	return power_supply_set_property(rpmd->usb_psy, psp, val);
}

// static int extcon_init(struct rt_pd_manager_data *rpmd)
// {
// 	int ret = 0;

// 	/*
// 	 * associate extcon with the dev as it could have a DT
// 	 * node which will be useful for extcon_get_edev_by_phandle()
// 	 */
// 	rpmd->extcon = devm_extcon_dev_allocate(rpmd->dev, rpm_extcon_cable);
// 	if (IS_ERR(rpmd->extcon)) {
// 		ret = PTR_ERR(rpmd->extcon);
// 		dev_err(rpmd->dev, "%s extcon dev alloc fail(%d)\n",
// 				   __func__, ret);
// 		goto out;
// 	}

// 	ret = devm_extcon_dev_register(rpmd->dev, rpmd->extcon);
// 	if (ret) {
// 		dev_err(rpmd->dev, "%s extcon dev reg fail(%d)\n",
// 				   __func__, ret);
// 		goto out;
// 	}

// 	/* Support reporting polarity and speed via properties */
// 	extcon_set_property_capability(rpmd->extcon, EXTCON_USB,
// 				       EXTCON_PROP_USB_TYPEC_POLARITY);
// 	extcon_set_property_capability(rpmd->extcon, EXTCON_USB,
// 				       EXTCON_PROP_USB_SS);
// #if (LINUX_VERSION_CODE < KERNEL_VERSION(5, 4, 0))
// 	extcon_set_property_capability(rpmd->extcon, EXTCON_USB,
// 				       EXTCON_PROP_USB_TYPEC_MED_HIGH_CURRENT);
// #endif /* (LINUX_VERSION_CODE < KERNEL_VERSION(5, 4, 0)) */
// 	extcon_set_property_capability(rpmd->extcon, EXTCON_USB_HOST,
// 				       EXTCON_PROP_USB_TYPEC_POLARITY);
// 	extcon_set_property_capability(rpmd->extcon, EXTCON_USB_HOST,
// 				       EXTCON_PROP_USB_SS);
// out:
// 	return ret;
// }

static inline void stop_usb_host(struct rt_pd_manager_data *rpmd)
{

	if(rpmd->extcon != NULL)

		extcon_set_state_sync(rpmd->extcon, EXTCON_USB_HOST, false);
}

static inline void start_usb_host(struct rt_pd_manager_data *rpmd)
{
	union extcon_property_value val = {.intval = 0};

	if(rpmd->extcon == NULL)
		return;


	val.intval = tcpm_inquire_cc_polarity(rpmd->tcpc);
	extcon_set_property(rpmd->extcon, EXTCON_USB_HOST,
			    EXTCON_PROP_USB_TYPEC_POLARITY, val);

	val.intval = 1;
	extcon_set_property(rpmd->extcon, EXTCON_USB_HOST,
			    EXTCON_PROP_USB_SS, val);

	extcon_set_state_sync(rpmd->extcon, EXTCON_USB_HOST, true);
}

static inline void stop_usb_peripheral(struct rt_pd_manager_data *rpmd)
{

	if(rpmd->extcon != NULL)

		extcon_set_state_sync(rpmd->extcon, EXTCON_USB, false);
}

static inline void start_usb_peripheral(struct rt_pd_manager_data *rpmd)
{
#if (LINUX_VERSION_CODE < KERNEL_VERSION(5, 4, 0))
	int rp = 0;
#endif /* (LINUX_VERSION_CODE < KERNEL_VERSION(5, 4, 0)) */
	union extcon_property_value val = {.intval = 0};

	if(rpmd->extcon == NULL)
		return;

	val.intval = tcpm_inquire_cc_polarity(rpmd->tcpc);
	extcon_set_property(rpmd->extcon, EXTCON_USB,
			    EXTCON_PROP_USB_TYPEC_POLARITY, val);

	val.intval = 1;
	extcon_set_property(rpmd->extcon, EXTCON_USB, EXTCON_PROP_USB_SS, val);
#if (LINUX_VERSION_CODE < KERNEL_VERSION(5, 4, 0))
	rp = tcpm_inquire_typec_remote_rp_curr(rpmd->tcpc);
	val.intval = rp > 500 ? 1 : 0;
	extcon_set_property(rpmd->extcon, EXTCON_USB,
			    EXTCON_PROP_USB_TYPEC_MED_HIGH_CURRENT, val);
#endif /* (LINUX_VERSION_CODE < KERNEL_VERSION(5, 4, 0)) */
	extcon_set_state_sync(rpmd->extcon, EXTCON_USB, true);
}


static void wakeup_source_init(struct wakeup_source *ws,
                                     const char *name)
{
	if (ws) {
        memset(ws, 0, sizeof(*ws));
        ws->name = name;
	}

    wakeup_source_add(ws);
}

static void wakeup_source_trash(struct wakeup_source *ws)
{
    wakeup_source_remove(ws);
    __pm_relax(ws);
}


static void set_otg_regulator(struct rt_pd_manager_data *rpmd,bool enabled)
{
	struct regulator *otg_reg = devm_regulator_get(rpmd->dev, "usb-otg-vbus");
	if(!otg_reg){
		dev_err(rpmd->dev, "%s: otg_reg == NULL\n", __func__);
		return;
	}

	if(enabled){
        if(!regulator_is_enabled(otg_reg)){
			dev_err(rpmd->dev, "%s - otg regulator_enable\n", __func__);
			regulator_enable(otg_reg);

			if (!rpmd->otg_wakelock.active) {
				__pm_stay_awake(&rpmd->otg_wakelock);
			}

		}
    }else{
        if(regulator_is_enabled(otg_reg)){
			dev_err(rpmd->dev, "%s - otg regulator_disable\n", __func__);
			regulator_disable(otg_reg);

			if (rpmd->otg_wakelock.active) {
				__pm_relax(&rpmd->otg_wakelock);
			}

		}
    }
}

static void usb_dwork_handler(struct work_struct *work)
{
	int ret = 0;
	struct delayed_work *dwork = to_delayed_work(work);
	struct rt_pd_manager_data *rpmd =
		container_of(dwork, struct rt_pd_manager_data, usb_dwork);
	enum dr usb_dr = rpmd->usb_dr;
	union power_supply_propval val = {.intval = 0};

	if (usb_dr < DR_IDLE || usb_dr >= DR_MAX) {
		dev_err(rpmd->dev, "%s invalid usb_dr = %d\n",
				   __func__, usb_dr);
		return;
	}
	ret = smblib_get_prop(rpmd,
			POWER_SUPPLY_PROP_TX_ADAPTER, &val);

	dev_err(rpmd->dev, "%s %s\n", __func__, dr_names[usb_dr]);

	switch (usb_dr) {
	case DR_IDLE:
	case DR_MAX:
		stop_usb_peripheral(rpmd);
		stop_usb_host(rpmd);
		break;
	case DR_DEVICE:
#ifndef HUSB_GPIO_CFG
		ret = smblib_get_prop(rpmd,
			POWER_SUPPLY_PROP_TX_ADAPTER, &val);
#endif /* HUSB_GPIO_CFG */
	//	ret = 0;
	//	val.intval = POWER_SUPPLY_TYPE_UNKNOWN;
		dev_err(rpmd->dev, "%s polling_cnt = %d, ret = %d type = %d\n",
				    __func__, ++rpmd->usb_type_polling_cnt,
				    ret, val.intval);
		if (ret < 0 || val.intval == POWER_SUPPLY_TYPE_UNKNOWN) {
			if (rpmd->usb_type_polling_cnt <
			    USB_TYPE_POLLING_CNT_MAX)
				schedule_delayed_work(&rpmd->usb_dwork,
						msecs_to_jiffies(
						USB_TYPE_POLLING_INTERVAL));
			break;
		} else if (val.intval != POWER_SUPPLY_TYPE_USB &&
			   val.intval != POWER_SUPPLY_TYPE_USB_CDP &&
			   val.intval != POWER_SUPPLY_TYPE_USB_FLOAT &&
			   val.intval != POWER_SUPPLY_TYPE_USB_PD)
			break;
	case DR_HOST_TO_DEVICE:

		stop_usb_host(rpmd);
		start_usb_peripheral(rpmd);

		break;
	case DR_HOST:
	case DR_DEVICE_TO_HOST:

		stop_usb_peripheral(rpmd);
		start_usb_host(rpmd);

		break;
	}
}

static void pd_sink_set_vol_and_cur(struct rt_pd_manager_data *rpmd,
				    int mv, int ma, uint8_t type)
{
	const int micro_5v = 5000000;
	unsigned long sel = 0;
	union power_supply_propval val = {.intval = 0};

	/* Charger plug-in first time */
	// smblib_get_prop(rpmd, POWER_SUPPLY_PROP_PD_ACTIVE, &val);
	val.intval = rpmd->POWER_SUPPLY_PROP_PD_ACTIVE;
	if (val.intval == POWER_SUPPLY_PD_INACTIVE) {
		val.intval = POWER_SUPPLY_PD_ACTIVE;
		// smblib_set_prop(rpmd, POWER_SUPPLY_PROP_PD_ACTIVE, &val);
		rpmd->POWER_SUPPLY_PROP_PD_ACTIVE = val.intval;
	}

	switch (type) {
	case TCP_VBUS_CTRL_PD_HRESET:
	case TCP_VBUS_CTRL_PD_PR_SWAP:
	case TCP_VBUS_CTRL_PD_REQUEST:
		set_bit(0, &sel);
		set_bit(1, &sel);
		val.intval = mv * 1000;
		break;
	case TCP_VBUS_CTRL_PD_STANDBY_UP:
		set_bit(1, &sel);
		val.intval = mv * 1000;
		break;
	case TCP_VBUS_CTRL_PD_STANDBY_DOWN:
		set_bit(0, &sel);
		val.intval = mv * 1000;
		break;
	default:
		break;
	}
	if (val.intval < micro_5v)
		val.intval = micro_5v;
	if (test_bit(0, &sel))
		// smblib_set_prop(rpmd, POWER_SUPPLY_PROP_PD_VOLTAGE_MIN, &val);
		rpmd->POWER_SUPPLY_PROP_PD_VOLTAGE_MIN = val.intval;
	if (test_bit(1, &sel))
		// smblib_set_prop(rpmd, POWER_SUPPLY_PROP_PD_VOLTAGE_MAX, &val);
		rpmd->POWER_SUPPLY_PROP_PD_VOLTAGE_MAX = val.intval;

	val.intval = ma * 1000;
	// smblib_set_prop(rpmd, POWER_SUPPLY_PROP_PD_CURRENT_MAX, &val);
	rpmd->POWER_SUPPLY_PROP_PD_CURRENT_MAX = val.intval;
}

static int rt_get_pd_power_cap(struct rt_pd_manager_data *rpmd, struct tcpm_power_cap_list *cap_val_list)
{
	int i;
	struct tcpm_remote_power_cap remote_cap;
	remote_cap.nr = 0;
	remote_cap.selected_cap_idx = 0;
    //FIXME:
	tcpm_get_remote_power_cap(rpmd->tcpc, &remote_cap);
	if (remote_cap.nr != 0) {
		cap_val_list->nr = remote_cap.nr;
		printk("nr:%d idx:%d\n",remote_cap.nr, remote_cap.selected_cap_idx - 1);
		for (i = 0; i < remote_cap.nr; i++) {
			cap_val_list->cap_val[i].max_mv = remote_cap.max_mv[i];
			cap_val_list->cap_val[i].min_mv = remote_cap.min_mv[i];
			cap_val_list->cap_val[i].ma = remote_cap.ma[i];
			cap_val_list->cap_val[i].type = remote_cap.type[i];

		    printk("%s %d mv:[%d,%d] ma:%d type: %d\n",__func__, i, remote_cap.min_mv[i],
		           remote_cap.max_mv[i], remote_cap.ma[i],remote_cap.type[i]);
		}

		return remote_cap.nr;
	}
	return 0;
}
#define LINE_RESISTANCE_MOHM 250
static int rt_set_pd_power_cap(struct rt_pd_manager_data *rpmd, struct tcpm_power_cap_list cap_val_list, unsigned int mUI)
{

	struct tcpm_power_cap_val temp_cap_val;
	int ret = 0;
	int i;
	int select_ma;
	int delta_volt;
	int select_mv;

	temp_cap_val.min_mv = cap_val_list.cap_val[0].min_mv;
	temp_cap_val.ma = cap_val_list.cap_val[0].ma;
	for(i=0; i<cap_val_list.nr; i++)
	{
		if(cap_val_list.cap_val[i].type == 0)
		{
			if(cap_val_list.cap_val[i].min_mv != 0){
				temp_cap_val.min_mv = cap_val_list.cap_val[i].min_mv;
				temp_cap_val.ma = cap_val_list.cap_val[i].ma;
			}
			if(cap_val_list.cap_val[i].min_mv * cap_val_list.cap_val[i].ma >= mUI)
			{
				if(cap_val_list.cap_val[i].min_mv * cap_val_list.cap_val[i].ma < PD_POWER_LIMIT_MAX)
					break;
				else{
					if(i != 0){
						cap_val_list.cap_val[i].min_mv = cap_val_list.cap_val[i-1].min_mv;
						cap_val_list.cap_val[i].ma = cap_val_list.cap_val[i-1].ma;
					}
					break;
				}
			}
		}
	}
	if(i == cap_val_list.nr){
		cap_val_list.cap_val[i].min_mv = temp_cap_val.min_mv;
		cap_val_list.cap_val[i].ma = temp_cap_val.ma;
	}
	delta_volt = LINE_RESISTANCE_MOHM * cap_val_list.cap_val[i].ma;
	select_ma = cap_val_list.cap_val[i].ma*1000;
	select_mv = cap_val_list.cap_val[i].min_mv*1000 - delta_volt;
	ret |= tcpm_set_remote_power_cap(rpmd->tcpc,cap_val_list.cap_val[i].min_mv, cap_val_list.cap_val[i].ma);
	printk("pd select mv: %d ,ma: %d \n",cap_val_list.cap_val[i].min_mv,cap_val_list.cap_val[i].ma);
	mmi_charger_set_pd_power_cap(select_ma, select_mv);


	if(!ret)
		return TCPM_SUCCESS;

	return TCPM_ERROR_PUT_EVENT;
}
void rt_set_pd_power_cap_work(unsigned int mUI)
{
	struct tcpm_power_cap_list cap_val_list;
	struct platform_device *pdev;
	struct rt_pd_manager_data *rpmd;

	struct device_node * np = of_find_compatible_node(NULL, NULL, "richtek,rt-pd-manager");
	if (!np) {
		pr_err("can't find compatible node richtek,rt-pd-manager\n");
		return;
	}
	if (of_device_is_compatible(np, "richtek,rt-pd-manager")) {
		pdev = of_find_device_by_node(np);
		if (!pdev)
			return;
	}

	rpmd = platform_get_drvdata(pdev);

	if(IS_ERR_OR_NULL(rpmd)){
		return;
	}

	rt_get_pd_power_cap(rpmd, &cap_val_list);
	// mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, false);
	rt_set_pd_power_cap(rpmd, cap_val_list, mUI);
}

static int pd_tcp_notifier_call(struct notifier_block *nb,
				unsigned long event, void *data)
{
	int ret = 0;
	struct tcp_notify *noti = data;
	struct rt_pd_manager_data *rpmd =
		container_of(nb, struct rt_pd_manager_data, pd_nb);
	uint8_t old_state = TYPEC_UNATTACHED, new_state = TYPEC_UNATTACHED;
	enum typec_pwr_opmode opmode = TYPEC_PWR_MODE_USB;
	uint32_t partner_vdos[VDO_MAX_NR];
	union power_supply_propval val = {.intval = 0};

	switch (event) {
	case TCP_NOTIFY_SINK_VBUS:
		rpmd->sink_mv_new = noti->vbus_state.mv;
		rpmd->sink_ma_new = noti->vbus_state.ma;
		dev_info(rpmd->dev, "%s sink vbus %dmV %dmA type(0x%02X)\n",
				    __func__, rpmd->sink_mv_new,
				    rpmd->sink_ma_new, noti->vbus_state.type);

		if ((rpmd->sink_mv_new != rpmd->sink_mv_old) ||
		    (rpmd->sink_ma_new != rpmd->sink_ma_old)) {
			rpmd->sink_mv_old = rpmd->sink_mv_new;
			rpmd->sink_ma_old = rpmd->sink_ma_new;
			if (rpmd->sink_mv_new && rpmd->sink_ma_new) {
				/* enable VBUS power path */
#ifdef HUSB_GPIO_CFG
				gpio_set_value(HUSB_SINK_VBUS_PATH_EN, 1);
				dev_info(rpmd->dev, "%s - sink vbus path enabled\n",
							__func__);
#endif /* HUSB_GPIO_CFG */
			} else {
				/* disable VBUS power path */
#ifdef HUSB_GPIO_CFG
				gpio_set_value(HUSB_SINK_VBUS_PATH_EN, 0);
				dev_info(rpmd->dev, "%s - sink vbus path disabled\n",
							__func__);
#endif /* HUSB_GPIO_CFG */
			}
		}
#ifndef HUSB_GPIO_CFG
		if (noti->vbus_state.type & TCP_VBUS_CTRL_PD_DETECT)
			pd_sink_set_vol_and_cur(rpmd, rpmd->sink_mv_new,
					  rpmd->sink_ma_new,
					  noti->vbus_state.type);
#endif /* HUSB_GPIO_CFG */
		break;
	case TCP_NOTIFY_SOURCE_VBUS:
		dev_info(rpmd->dev, "%s source vbus %dmV\n",
				    __func__, noti->vbus_state.mv);
		/* enable/disable OTG power output */
		if (noti->vbus_state.mv == 5000){
			dev_err(rpmd->dev, "%s - source vbus 5v output\n", __func__);
			set_otg_regulator(rpmd,true);
		} else {
			set_otg_regulator(rpmd,false);
			dev_err(rpmd->dev, "%s - source vbus 0v output\n", __func__);
		}
#ifdef HUSB_GPIO_CFG
		if (noti->vbus_state.mv == 5000){
			gpio_set_value(HUSB_OTG_VBUS_PATH_EN, 1);
			gpio_set_value(HUSB_OTG_VBUS_OUT_EN, 1);
			dev_info(rpmd->dev, "%s - source vbus 5v output\n", __func__);
		}
		else {
			gpio_set_value(HUSB_OTG_VBUS_OUT_EN, 0);
			gpio_set_value(HUSB_OTG_VBUS_PATH_EN, 0);
			dev_info(rpmd->dev, "%s - source vbus 0v output\n", __func__);
		}
		break;
	case TCP_NOTIFY_SOURCE_VCONN:
		dev_info(rpmd->dev, "%s source vconn %d\n",
				    __func__, noti->en_state.en);
		/* enable/disable VCONN power output */
		if (noti->en_state.en == true){
			gpio_set_value(HUSB_VCONN_PWR_EN, 1);
			dev_info(rpmd->dev, "%s - source vconn on 5v,gpio_26=high\n",
						__func__);
		}
		else {
			gpio_set_value(HUSB_VCONN_PWR_EN, 0);
			dev_info(rpmd->dev, "%s - source vconn off 0v,gpio_26=low\n",
						__func__);
		}
#endif /* HUSB_GPIO_CFG */
		break;
	case TCP_NOTIFY_TYPEC_STATE:
		old_state = noti->typec_state.old_state;
		new_state = noti->typec_state.new_state;
		if (old_state == TYPEC_UNATTACHED &&
		    (new_state == TYPEC_ATTACHED_SNK ||
		     new_state == TYPEC_ATTACHED_NORP_SRC ||
		     new_state == TYPEC_ATTACHED_CUSTOM_SRC ||
		     new_state == TYPEC_ATTACHED_DBGACC_SNK)) {
			dev_info(rpmd->dev,
				 "%s Charger plug in, polarity = %d\n",
				 __func__, noti->typec_state.polarity);


			if(rpmd->charger_extcon.mmi_chg != NULL)
				rpmd->charger_extcon.mmi_chg->typec_cc_orientation = noti->typec_state.polarity;


			/*
			 * start charger type detection,
			 * and enable device connection
			 */
			cancel_delayed_work_sync(&rpmd->usb_dwork);
			rpmd->usb_dr = DR_DEVICE;
			rpmd->usb_type_polling_cnt = 0;
			schedule_delayed_work(&rpmd->usb_dwork,
					      msecs_to_jiffies(
					      USB_TYPE_POLLING_INTERVAL));
			typec_set_data_role(rpmd->typec_port, TYPEC_DEVICE);
			typec_set_pwr_role(rpmd->typec_port, TYPEC_SINK);
			typec_set_pwr_opmode(rpmd->typec_port,
					     noti->typec_state.rp_level -
					     TYPEC_CC_VOLT_SNK_DFT);
			typec_set_vconn_role(rpmd->typec_port, TYPEC_SINK);
		} else if ((old_state == TYPEC_ATTACHED_SNK ||
			    old_state == TYPEC_ATTACHED_NORP_SRC ||
			    old_state == TYPEC_ATTACHED_CUSTOM_SRC ||
			    old_state == TYPEC_ATTACHED_DBGACC_SNK) &&
			    new_state == TYPEC_UNATTACHED) {
			dev_info(rpmd->dev, "%s Charger plug out\n", __func__);


			if(rpmd->charger_extcon.mmi_chg != NULL)
				rpmd->charger_extcon.mmi_chg->typec_cc_orientation = 2;


			/*
			 * report charger plug-out,
			 * and disable device connection
			 */
			cancel_delayed_work_sync(&rpmd->usb_dwork);
			rpmd->usb_dr = DR_IDLE;
			schedule_delayed_work(&rpmd->usb_dwork, 0);
		} else if (old_state == TYPEC_UNATTACHED &&
			   (new_state == TYPEC_ATTACHED_SRC ||
			    new_state == TYPEC_ATTACHED_DEBUG)) {
			dev_info(rpmd->dev,
				 "%s OTG plug in, polarity = %d\n",
				 __func__, noti->typec_state.polarity);


			if(rpmd->charger_extcon.mmi_chg != NULL)
				rpmd->charger_extcon.mmi_chg->typec_cc_orientation = noti->typec_state.polarity;


			/* enable host connection */
			cancel_delayed_work_sync(&rpmd->usb_dwork);
			rpmd->usb_dr = DR_HOST;
			schedule_delayed_work(&rpmd->usb_dwork, 0);
			typec_set_data_role(rpmd->typec_port, TYPEC_HOST);
			typec_set_pwr_role(rpmd->typec_port, TYPEC_SOURCE);
			switch (noti->typec_state.local_rp_level) {
			case TYPEC_CC_RP_3_0:
				opmode = TYPEC_PWR_MODE_3_0A;
				break;
			case TYPEC_CC_RP_1_5:
				opmode = TYPEC_PWR_MODE_1_5A;
				break;
			case TYPEC_CC_RP_DFT:
			default:
				opmode = TYPEC_PWR_MODE_USB;
				break;
			}
			typec_set_pwr_opmode(rpmd->typec_port, opmode);
			typec_set_vconn_role(rpmd->typec_port, TYPEC_SOURCE);
		} else if ((old_state == TYPEC_ATTACHED_SRC ||
			    old_state == TYPEC_ATTACHED_DEBUG) &&
			    new_state == TYPEC_UNATTACHED) {
			dev_info(rpmd->dev, "%s OTG plug out\n", __func__);


			if(rpmd->charger_extcon.mmi_chg != NULL)
				rpmd->charger_extcon.mmi_chg->typec_cc_orientation = 2;


			/* disable host connection */
			cancel_delayed_work_sync(&rpmd->usb_dwork);
			rpmd->usb_dr = DR_IDLE;
			schedule_delayed_work(&rpmd->usb_dwork, 0);
		} else if (old_state == TYPEC_UNATTACHED &&
			   new_state == TYPEC_ATTACHED_AUDIO) {
			dev_info(rpmd->dev, "%s Audio plug in\n", __func__);
			/* enable AudioAccessory connection */
		} else if (old_state == TYPEC_ATTACHED_AUDIO &&
			   new_state == TYPEC_UNATTACHED) {
			dev_info(rpmd->dev, "%s Audio plug out\n", __func__);
			/* disable AudioAccessory connection */
		}

		if (new_state == TYPEC_UNATTACHED) {
#ifndef HUSB_GPIO_CFG
			val.intval = 0;
			rpmd->POWER_SUPPLY_PROP_PD_USB_SUSPEND_SUPPORTED = val.intval;
			// smblib_set_prop(rpmd,
			// 	POWER_SUPPLY_PROP_PD_USB_SUSPEND_SUPPORTED,
			// 		&val);
			rpmd->POWER_SUPPLY_PROP_PD_ACTIVE = val.intval;
			// smblib_set_prop(rpmd, POWER_SUPPLY_PROP_PD_ACTIVE,
			// 		&val);
#endif /* HUSB_GPIO_CFG */
			typec_unregister_partner(rpmd->partner);
			rpmd->partner = NULL;
			if (rpmd->typec_caps.prefer_role == TYPEC_SOURCE) {
				typec_set_data_role(rpmd->typec_port,
						    TYPEC_HOST);
				typec_set_pwr_role(rpmd->typec_port,
						   TYPEC_SOURCE);
				typec_set_pwr_opmode(rpmd->typec_port,
						     TYPEC_PWR_MODE_USB);
				typec_set_vconn_role(rpmd->typec_port,
						     TYPEC_SOURCE);
			} else {
				typec_set_data_role(rpmd->typec_port,
						    TYPEC_DEVICE);
				typec_set_pwr_role(rpmd->typec_port,
						   TYPEC_SINK);
				typec_set_pwr_opmode(rpmd->typec_port,
						     TYPEC_PWR_MODE_USB);
				typec_set_vconn_role(rpmd->typec_port,
						     TYPEC_SINK);
			}
		} else if (!rpmd->partner) {
			memset(&rpmd->partner_identity, 0,
			       sizeof(rpmd->partner_identity));
			rpmd->partner_desc.usb_pd = false;
			switch (new_state) {
			case TYPEC_ATTACHED_AUDIO:
				rpmd->partner_desc.accessory =
					TYPEC_ACCESSORY_AUDIO;
				break;
			case TYPEC_ATTACHED_DEBUG:
			case TYPEC_ATTACHED_DBGACC_SNK:
			case TYPEC_ATTACHED_CUSTOM_SRC:
				rpmd->partner_desc.accessory =
					TYPEC_ACCESSORY_DEBUG;
				break;
			default:
				rpmd->partner_desc.accessory =
					TYPEC_ACCESSORY_NONE;
				break;
			}
			rpmd->partner = typec_register_partner(rpmd->typec_port,
					&rpmd->partner_desc);
			if (IS_ERR(rpmd->partner)) {
				ret = PTR_ERR(rpmd->partner);
				dev_notice(rpmd->dev,
				"%s typec register partner fail(%d)\n",
					   __func__, ret);
			}
		}

		if (new_state == TYPEC_ATTACHED_SNK) {
			switch (noti->typec_state.rp_level) {
				/* SNK_RP_3P0 */
				case TYPEC_CC_VOLT_SNK_3_0:
					break;
				/* SNK_RP_1P5 */
				case TYPEC_CC_VOLT_SNK_1_5:
					break;
				/* SNK_RP_STD */
				case TYPEC_CC_VOLT_SNK_DFT:
				default:
					break;
			}
		} else if (new_state == TYPEC_ATTACHED_CUSTOM_SRC ||
			   new_state == TYPEC_ATTACHED_DBGACC_SNK) {
			switch (noti->typec_state.rp_level) {
				/* DAM_3000 */
				case TYPEC_CC_VOLT_SNK_3_0:
					break;
				/* DAM_1500 */
				case TYPEC_CC_VOLT_SNK_1_5:
					break;
				/* DAM_500 */
				case TYPEC_CC_VOLT_SNK_DFT:
				default:
					break;
			}
		} else if (new_state == TYPEC_ATTACHED_NORP_SRC) {
			/* Both CCs are open */
		}
		break;
	case TCP_NOTIFY_PR_SWAP:
		dev_info(rpmd->dev, "%s power role swap, new role = %d\n",
				    __func__, noti->swap_state.new_role);
		if (noti->swap_state.new_role == PD_ROLE_SINK) {
			dev_info(rpmd->dev, "%s swap power role to sink\n",
					    __func__);
			/*
			 * report charger plug-in without charger type detection
			 * to not interfering with USB2.0 communication
			 */
#ifndef HUSB_GPIO_CFG
			val.intval = 10;
			rpmd->POWER_SUPPLY_PROP_PD_ACTIVE = val.intval;
			// smblib_set_prop(rpmd, POWER_SUPPLY_PROP_PD_ACTIVE,
			// 		&val);
#endif /* HUSB_GPIO_CFG */
			typec_set_pwr_role(rpmd->typec_port, TYPEC_SINK);
		} else if (noti->swap_state.new_role == PD_ROLE_SOURCE) {
			dev_info(rpmd->dev, "%s swap power role to source\n",
					    __func__);
			/* report charger plug-out */

			typec_set_pwr_role(rpmd->typec_port, TYPEC_SOURCE);
		}
		break;
	case TCP_NOTIFY_DR_SWAP:
		dev_info(rpmd->dev, "%s data role swap, new role = %d\n",
				    __func__, noti->swap_state.new_role);
		if (noti->swap_state.new_role == PD_ROLE_UFP) {
			dev_info(rpmd->dev, "%s swap data role to device\n",
					    __func__);
			/*
			 * disable host connection,
			 * and enable device connection
			 */
			cancel_delayed_work_sync(&rpmd->usb_dwork);
			rpmd->usb_dr = DR_HOST_TO_DEVICE;
			schedule_delayed_work(&rpmd->usb_dwork, 0);
			typec_set_data_role(rpmd->typec_port, TYPEC_DEVICE);
		} else if (noti->swap_state.new_role == PD_ROLE_DFP) {
			dev_info(rpmd->dev, "%s swap data role to host\n",
					    __func__);
			/*
			 * disable device connection,
			 * and enable host connection
			 */
			cancel_delayed_work_sync(&rpmd->usb_dwork);
			rpmd->usb_dr = DR_DEVICE_TO_HOST;
			schedule_delayed_work(&rpmd->usb_dwork, 0);
			typec_set_data_role(rpmd->typec_port, TYPEC_HOST);
		}
		break;
	case TCP_NOTIFY_VCONN_SWAP:
		dev_info(rpmd->dev, "%s vconn role swap, new role = %d\n",
				    __func__, noti->swap_state.new_role);
		if (noti->swap_state.new_role) {
			dev_info(rpmd->dev, "%s swap vconn role to on\n",
					    __func__);
			typec_set_vconn_role(rpmd->typec_port, TYPEC_SOURCE);
		} else {
			dev_info(rpmd->dev, "%s swap vconn role to off\n",
					    __func__);
			typec_set_vconn_role(rpmd->typec_port, TYPEC_SINK);
		}
		break;
	case TCP_NOTIFY_EXT_DISCHARGE:
		dev_info(rpmd->dev, "%s ext discharge = %d\n",
				    __func__, noti->en_state.en);
		/* enable/disable VBUS discharge */
#ifdef HUSB_GPIO_CFG
		if (noti->en_state.en) {
			/*
			 * if enabled, husb311 evk board only have 13.2ms vbus off timing,
			 * so, totalphase cannot detect it, need to use osc.
			 */
			/* gpio_set_value(HUSB_OTG_VBUS_DISC_EN, 1); */
			dev_info(rpmd->dev, "%s - EXT_DISCHARGE, true\n", __func__);
		} else {
			gpio_set_value(HUSB_OTG_VBUS_DISC_EN, 0);
			dev_info(rpmd->dev, "%s - EXT_DISCHARGE, false\n", __func__);
		}
#endif /* HUSB_GPIO_CFG */
		break;
	case TCP_NOTIFY_PD_STATE:
		dev_info(rpmd->dev, "%s pd state = %d\n",
				    __func__, noti->pd_state.connected);
		switch (noti->pd_state.connected) {
		case PD_CONNECT_NONE:

			if(rpmd->charger_extcon.mmi_chg != NULL){
				rpmd->charger_extcon.mmi_chg->is_pd_status = false;
				mmi_charger_update_charging_status();
				rpmd->charger_extcon.mmi_chg->can_set_pdcharger_one_time = true;
				dev_info(rpmd->dev, "%s pd state = %d\n",
				    __func__,rpmd->charger_extcon.mmi_chg->is_pd_status);
				mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, true);
			}

			break;
		case PD_CONNECT_HARD_RESET:
			break;
		case PD_CONNECT_PE_READY_SNK:
		case PD_CONNECT_PE_READY_SNK_PD30:
		case PD_CONNECT_PE_READY_SNK_APDO:

			if(rpmd->charger_extcon.mmi_chg != NULL){
				dev_info(rpmd->dev, "%s pd state = %d\n",
					__func__,rpmd->charger_extcon.mmi_chg->is_pd_status);
				rpmd->charger_extcon.mmi_chg->is_pd_status = true;
				mmi_setup_pd_charger_up_input_voltage_current();
			}

			ret = tcpm_inquire_dpm_flags(rpmd->tcpc);
#ifndef HUSB_GPIO_CFG
			val.intval = ret & DPM_FLAGS_PARTNER_USB_SUSPEND ?
				     1 : 0;
			rpmd->POWER_SUPPLY_PROP_PD_USB_SUSPEND_SUPPORTED = val.intval;
			// smblib_set_prop(rpmd,
			// 	POWER_SUPPLY_PROP_PD_USB_SUSPEND_SUPPORTED,
			// 		&val);
#endif /* HUSB_GPIO_CFG */
		case PD_CONNECT_PE_READY_SRC:
		case PD_CONNECT_PE_READY_SRC_PD30:
			/* update chg->pd_active */
#ifndef HUSB_GPIO_CFG
			val.intval = noti->pd_state.connected ==
				     PD_CONNECT_PE_READY_SNK_APDO ?
				     POWER_SUPPLY_PD_PPS_ACTIVE :
				     POWER_SUPPLY_PD_ACTIVE;
			// smblib_set_prop(rpmd, POWER_SUPPLY_PROP_PD_ACTIVE,
			// 		&val);
			rpmd->POWER_SUPPLY_PROP_PD_ACTIVE = val.intval;
			pd_sink_set_vol_and_cur(rpmd, rpmd->sink_mv_old,
						rpmd->sink_ma_old,
						TCP_VBUS_CTRL_PD_STANDBY);
#endif /* HUSB_GPIO_CFG */
			typec_set_pwr_opmode(rpmd->typec_port,
					     TYPEC_PWR_MODE_PD);
			if (!rpmd->partner)
				break;
			ret = tcpm_inquire_pd_partner_inform(rpmd->tcpc,
							     partner_vdos);
			if (ret != TCPM_SUCCESS)
				break;
			rpmd->partner_identity.id_header = partner_vdos[0];
			rpmd->partner_identity.cert_stat = partner_vdos[1];
			rpmd->partner_identity.product = partner_vdos[2];
			typec_partner_set_identity(rpmd->partner);
			break;
		};
		break;
	case TCP_NOTIFY_HARD_RESET_STATE:
		switch (noti->hreset_state.state) {
		case TCP_HRESET_SIGNAL_SEND:
		case TCP_HRESET_SIGNAL_RECV:
			val.intval = 1;
			break;
		default:
			val.intval = 0;
			break;
		}
#ifndef HUSB_GPIO_CFG
		// smblib_set_prop(rpmd, POWER_SUPPLY_PROP_PD_IN_HARD_RESET, &val);
		rpmd->POWER_SUPPLY_PROP_PD_IN_HARD_RESET = val.intval;
#endif /* HUSB_GPIO_CFG */
		break;
	default:
		break;
	};
	return NOTIFY_OK;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0))
static int tcpc_typec_try_role(struct typec_port *port, int role)
{
	struct rt_pd_manager_data *rpmd = typec_get_drvdata(port);
#else
static int tcpc_typec_try_role(const struct typec_capability *cap, int role)
{
	struct rt_pd_manager_data *rpmd =
		container_of(cap, struct rt_pd_manager_data, typec_caps);
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0)) */
	uint8_t typec_role = TYPEC_ROLE_UNKNOWN;

	dev_info(rpmd->dev, "%s role = %d\n", __func__, role);

	switch (role) {
	case TYPEC_NO_PREFERRED_ROLE:
		typec_role = TYPEC_ROLE_DRP;
		break;
	case TYPEC_SINK:
		typec_role = TYPEC_ROLE_TRY_SNK;
		break;
	case TYPEC_SOURCE:
		typec_role = TYPEC_ROLE_TRY_SRC;
		break;
	default:
		return 0;
	}

	return tcpm_typec_change_role_postpone(rpmd->tcpc, typec_role, true);
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0))
static int tcpc_typec_dr_set(struct typec_port *port, enum typec_data_role role)
{
	struct rt_pd_manager_data *rpmd = typec_get_drvdata(port);
#else
static int tcpc_typec_dr_set(const struct typec_capability *cap,
			     enum typec_data_role role)
{
	struct rt_pd_manager_data *rpmd =
		container_of(cap, struct rt_pd_manager_data, typec_caps);
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0)) */
	int ret = 0;
	uint8_t data_role = tcpm_inquire_pd_data_role(rpmd->tcpc);
	bool do_swap = false;

	dev_info(rpmd->dev, "%s role = %d\n", __func__, role);

	if (role == TYPEC_HOST) {
		if (data_role == PD_ROLE_UFP) {
			do_swap = true;
			data_role = PD_ROLE_DFP;
		}
	} else if (role == TYPEC_DEVICE) {
		if (data_role == PD_ROLE_DFP) {
			do_swap = true;
			data_role = PD_ROLE_UFP;
		}
	} else {
		dev_err(rpmd->dev, "%s invalid role\n", __func__);
		return -EINVAL;
	}

	if (do_swap) {
		ret = tcpm_dpm_pd_data_swap(rpmd->tcpc, data_role, NULL);
		if (ret != TCPM_SUCCESS) {
			dev_err(rpmd->dev, "%s data role swap fail(%d)\n",
					   __func__, ret);
			return -EPERM;
		}
	}

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0))
static int tcpc_typec_pr_set(struct typec_port *port, enum typec_role role)
{
	struct rt_pd_manager_data *rpmd = typec_get_drvdata(port);
#else
static int tcpc_typec_pr_set(const struct typec_capability *cap,
			     enum typec_role role)
{
	struct rt_pd_manager_data *rpmd =
		container_of(cap, struct rt_pd_manager_data, typec_caps);
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0)) */
	int ret = 0;
	uint8_t power_role = tcpm_inquire_pd_power_role(rpmd->tcpc);
	bool do_swap = false;

	dev_info(rpmd->dev, "%s role = %d\n", __func__, role);

	if (role == TYPEC_SOURCE) {
		if (power_role == PD_ROLE_SINK) {
			do_swap = true;
			power_role = PD_ROLE_SOURCE;
		}
	} else if (role == TYPEC_SINK) {
		if (power_role == PD_ROLE_SOURCE) {
			do_swap = true;
			power_role = PD_ROLE_SINK;
		}
	} else {
		dev_err(rpmd->dev, "%s invalid role\n", __func__);
		return -EINVAL;
	}

	if (do_swap) {
		ret = tcpm_dpm_pd_power_swap(rpmd->tcpc, power_role, NULL);
		if (ret == TCPM_ERROR_NO_PD_CONNECTED)
			ret = tcpm_typec_role_swap(rpmd->tcpc);
		if (ret != TCPM_SUCCESS) {
			dev_err(rpmd->dev, "%s power role swap fail(%d)\n",
					   __func__, ret);
			return -EPERM;
		}
	}

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0))
static int tcpc_typec_vconn_set(struct typec_port *port, enum typec_role role)
{
	struct rt_pd_manager_data *rpmd = typec_get_drvdata(port);
#else
static int tcpc_typec_vconn_set(const struct typec_capability *cap,
				enum typec_role role)
{
	struct rt_pd_manager_data *rpmd =
		container_of(cap, struct rt_pd_manager_data, typec_caps);
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0)) */
	int ret = 0;
	uint8_t vconn_role = tcpm_inquire_pd_vconn_role(rpmd->tcpc);
	bool do_swap = false;

	dev_info(rpmd->dev, "%s role = %d\n", __func__, role);

	if (role == TYPEC_SOURCE) {
		if (vconn_role == PD_ROLE_VCONN_OFF) {
			do_swap = true;
			vconn_role = PD_ROLE_VCONN_ON;
		}
	} else if (role == TYPEC_SINK) {
		if (vconn_role == PD_ROLE_VCONN_ON) {
			do_swap = true;
			vconn_role = PD_ROLE_VCONN_OFF;
		}
	} else {
		dev_err(rpmd->dev, "%s invalid role\n", __func__);
		return -EINVAL;
	}

	if (do_swap) {
		ret = tcpm_dpm_pd_vconn_swap(rpmd->tcpc, vconn_role, NULL);
		if (ret != TCPM_SUCCESS) {
			dev_err(rpmd->dev, "%s vconn role swap fail(%d)\n",
					   __func__, ret);
			return -EPERM;
		}
	}

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0))
static int tcpc_typec_port_type_set(struct typec_port *port,
				    enum typec_port_type type)
{
	struct rt_pd_manager_data *rpmd = typec_get_drvdata(port);
	const struct typec_capability *cap = &rpmd->typec_caps;
#else
static int tcpc_typec_port_type_set(const struct typec_capability *cap,
				    enum typec_port_type type)
{
	struct rt_pd_manager_data *rpmd =
		container_of(cap, struct rt_pd_manager_data, typec_caps);
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0)) */
	bool as_sink = tcpc_typec_is_act_as_sink_role(rpmd->tcpc);
	uint8_t typec_role = TYPEC_ROLE_UNKNOWN;

	dev_info(rpmd->dev, "%s type = %d, as_sink = %d\n",
			    __func__, type, as_sink);

	switch (type) {
	case TYPEC_PORT_SNK:
		if (as_sink)
			return 0;
		break;
	case TYPEC_PORT_SRC:
		if (!as_sink)
			return 0;
		break;
	case TYPEC_PORT_DRP:
		if (cap->prefer_role == TYPEC_SOURCE)
			typec_role = TYPEC_ROLE_TRY_SRC;
		else if (cap->prefer_role == TYPEC_SINK)
			typec_role = TYPEC_ROLE_TRY_SNK;
		else
			typec_role = TYPEC_ROLE_DRP;
		return tcpm_typec_change_role(rpmd->tcpc, typec_role);
	default:
		return 0;
	}

	return tcpm_typec_role_swap(rpmd->tcpc);
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0))
const struct typec_operations tcpc_typec_ops = {
	.try_role = tcpc_typec_try_role,
	.dr_set = tcpc_typec_dr_set,
	.pr_set = tcpc_typec_pr_set,
	.vconn_set = tcpc_typec_vconn_set,
	.port_type_set = tcpc_typec_port_type_set,
};
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0)) */

static int typec_init(struct rt_pd_manager_data *rpmd)
{
	int ret = 0;
	uint8_t typec_role = tcpm_inquire_typec_role(rpmd->tcpc);

	rpmd->typec_caps.type = TYPEC_PORT_DRP;
	rpmd->typec_caps.data = TYPEC_PORT_DRD;
	rpmd->typec_caps.revision = 0x0120;
	rpmd->typec_caps.pd_revision = 0x0300;
	switch (typec_role) {
	case TYPEC_ROLE_SRC:
	case TYPEC_ROLE_TRY_SRC:
		rpmd->typec_caps.prefer_role = TYPEC_SOURCE;
		break;
	case TYPEC_ROLE_SNK:
	case TYPEC_ROLE_TRY_SNK:
		rpmd->typec_caps.prefer_role = TYPEC_SINK;
		break;
	default:
		rpmd->typec_caps.prefer_role = TYPEC_NO_PREFERRED_ROLE;
		break;
	}
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0))
	rpmd->typec_caps.driver_data = rpmd;
	rpmd->typec_caps.ops = &tcpc_typec_ops;
#else
	rpmd->typec_caps.try_role = tcpc_typec_try_role;
	rpmd->typec_caps.dr_set = tcpc_typec_dr_set;
	rpmd->typec_caps.pr_set = tcpc_typec_pr_set;
	rpmd->typec_caps.vconn_set = tcpc_typec_vconn_set;
	rpmd->typec_caps.port_type_set = tcpc_typec_port_type_set;
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0)) */

	rpmd->typec_port = typec_register_port(rpmd->dev, &rpmd->typec_caps);
	if (IS_ERR(rpmd->typec_port)) {
		ret = PTR_ERR(rpmd->typec_port);
		dev_err(rpmd->dev, "%s typec register port fail(%d)\n",
				   __func__, ret);
		goto out;
	}

	rpmd->partner_desc.identity = &rpmd->partner_identity;
out:
	return ret;
}


static int rt_get_charger_extcon(struct rt_pd_manager_data *rpmd)
{
	int ret = 0;
	rpmd->charger_extcon.psy = power_supply_get_by_name("mmi-charger");
	if(!rpmd->charger_extcon.psy){
		ret = -EINVAL;
	}
	else{
		rpmd->charger_extcon.mmi_chg = power_supply_get_drvdata(rpmd->charger_extcon.psy);
		if(!rpmd->charger_extcon.mmi_chg){
			ret = -EINVAL;
		}
		rpmd->extcon = rpmd->charger_extcon.mmi_chg->extcon;
		rpmd->charger_extcon.mmi_chg->mmi_setup_charger_powercap_from_pd = rt_set_pd_power_cap_work;
	}
	printk("%s :extcon:%p\n",__func__, rpmd->extcon);
	return ret;
}



void rt_set_typec_port(struct rt_pd_manager_data *rpmd)
{
	union power_supply_propval val = {.intval = 0};

	struct mmi_charger *mmi_chg = get_mmi_charger();
	if(mmi_chg != NULL && mmi_chg->master_charging_info_drv != NULL)
		mmi_charger_get_charger_state(mmi_chg->master_charging_info_drv);
	smblib_get_prop(rpmd, POWER_SUPPLY_PROP_TX_ADAPTER, &val);

	printk("%s %d\n",__func__,val.intval);
	if(val.intval != POWER_SUPPLY_TYPE_UNKNOWN)
	{
		typec_set_data_role(rpmd->typec_port, TYPEC_DEVICE);
		typec_set_pwr_role(rpmd->typec_port, TYPEC_SINK);
		typec_set_pwr_opmode(rpmd->typec_port, TYPEC_PWR_MODE_USB);
		typec_set_vconn_role(rpmd->typec_port, TYPEC_SINK);
		if (!rpmd->partner) {
			memset(&rpmd->partner_identity, 0, sizeof(rpmd->partner_identity));
			rpmd->partner_desc.usb_pd = false;
			rpmd->partner_desc.accessory = TYPEC_ACCESSORY_NONE;
			rpmd->partner = typec_register_partner(rpmd->typec_port, &rpmd->partner_desc);
		}
	}

}


#define MODEL_NAME "HUSB311\0"
static int rt_pd_manager_probe(struct platform_device *pdev)
{
	int ret = 0;
	static int probe_cnt = 0;
	struct rt_pd_manager_data *rpmd = NULL;
	union power_supply_propval val = {.intval = 0};

	dev_info(&pdev->dev, "%s (%s) probe_cnt = %d\n",
			     __func__, RT_PD_MANAGER_VERSION, ++probe_cnt);

	rpmd = devm_kzalloc(&pdev->dev, sizeof(*rpmd), GFP_KERNEL);
	if (!rpmd)
		return -ENOMEM;

	rpmd->dev = &pdev->dev;
#if 1
	rpmd->usb_psy = power_supply_get_by_name("usb");
	if (!rpmd->usb_psy) {
		dev_err(rpmd->dev, "%s get usb psy fail\n", __func__);
		ret = -EPROBE_DEFER;
		if (probe_cnt >= PROBE_CNT_MAX)
			goto out;
		else
			goto err_get_usb_psy;
	}
#endif
	rpmd->tcpc = tcpc_dev_get_by_name("type_c_port0");
	if (!rpmd->tcpc) {
		dev_err(rpmd->dev, "%s get tcpc dev fail\n", __func__);
		ret = -EPROBE_DEFER;
		if (probe_cnt >= PROBE_CNT_MAX)
			goto out;
		else
			goto err_get_tcpc_dev;
	}

	INIT_DELAYED_WORK(&rpmd->usb_dwork, usb_dwork_handler);
	rpmd->usb_dr = DR_IDLE;
	rpmd->usb_type_polling_cnt = 0;
	rpmd->sink_mv_old = -1;
	rpmd->sink_ma_old = -1;

	ret = typec_init(rpmd);
	if (ret < 0) {
		dev_err(rpmd->dev, "%s init typec fail(%d)\n", __func__, ret);
		ret = -EPROBE_DEFER;
		if (probe_cnt >= PROBE_CNT_MAX)
			goto out;
		else
			goto err_init_typec;
	}


	ret = rt_get_charger_extcon(rpmd);
	if (ret < 0) {
		dev_err(rpmd->dev, "%s init extcon(%d)\n", __func__, ret);
		ret = -EPROBE_DEFER;
		if (probe_cnt >= PROBE_CNT_MAX)
			goto out;
		else
			goto err_init_typec;
	}

	val.strval = MODEL_NAME;
	ret = smblib_set_prop(rpmd,
			POWER_SUPPLY_PROP_MODEL_NAME, &val);

	platform_set_drvdata(pdev, rpmd);

	rpmd->pd_nb.notifier_call = pd_tcp_notifier_call;
	ret = register_tcp_dev_notifier(rpmd->tcpc, &rpmd->pd_nb,
					TCP_NOTIFY_TYPE_ALL);
	if (ret < 0) {
		dev_err(rpmd->dev, "%s register tcpc notifier fail(%d)\n",
				   __func__, ret);
		ret = -EPROBE_DEFER;
		if (probe_cnt >= PROBE_CNT_MAX)
			goto out;
		else
			goto err_reg_tcpc_notifier;
	}

	rt_set_typec_port(rpmd);



	wakeup_source_init(&rpmd->otg_wakelock, "otgwakelock");


out:
	dev_info(rpmd->dev, "%s %s!!\n", __func__, ret == -EPROBE_DEFER ?
			    "Over probe cnt max" : "OK");
	return 0;

err_reg_tcpc_notifier:
	typec_unregister_port(rpmd->typec_port);
err_init_typec:
err_get_tcpc_dev:
err_get_usb_psy:
// err_init_extcon:
	return ret;
}

static int rt_pd_manager_remove(struct platform_device *pdev)
{
	int ret = 0;
	struct rt_pd_manager_data *rpmd = platform_get_drvdata(pdev);

	if (!rpmd)
		return -EINVAL;

	ret = unregister_tcp_dev_notifier(rpmd->tcpc, &rpmd->pd_nb,
					  TCP_NOTIFY_TYPE_ALL);
	if (ret < 0)
		dev_err(rpmd->dev, "%s unregister tcpc notifier fail(%d)\n",
				   __func__, ret);
	typec_unregister_port(rpmd->typec_port);

	wakeup_source_trash(&rpmd->otg_wakelock);

	return ret;
}

static const struct of_device_id rt_pd_manager_of_match[] = {
	{ .compatible = "richtek,rt-pd-manager" },
	{ }
};
MODULE_DEVICE_TABLE(of, rt_pd_manager_of_match);

static struct platform_driver rt_pd_manager_driver = {
	.driver = {
		.name = "rt-pd-manager",
		.of_match_table = of_match_ptr(rt_pd_manager_of_match),
	},
	.probe = rt_pd_manager_probe,
	.remove = rt_pd_manager_remove,
};
module_platform_driver(rt_pd_manager_driver);

MODULE_AUTHOR("Jeff Chang");
MODULE_DESCRIPTION("Richtek pd manager driver");
MODULE_LICENSE("GPL");
MODULE_VERSION(RT_PD_MANAGER_VERSION);

/*
 * Release Note
 * 0.0.8
 * (1) Add support for msm-5.4
 *
 * 0.0.7
 * (1) Set properties of usb_psy
 *
 * 0.0.6
 * (1) Register typec_port
 *
 * 0.0.5
 * (1) Control USB mode in delayed work
 * (2) Remove param_lock because pd_tcp_notifier_call() is single-entry
 *
 * 0.0.4
 * (1) Limit probe count
 *
 * 0.0.3
 * (1) Add extcon for controlling USB mode
 *
 * 0.0.2
 * (1) Initialize old_state and new_state
 *
 * 0.0.1
 * (1) Add all possible notification events
 */
