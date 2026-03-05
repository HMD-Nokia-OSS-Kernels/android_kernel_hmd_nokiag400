// SPDX-License-Identifier: GPL-1.0

/*
 * Copyright (c) 2022 Huaqin Inc.
 */

#include <linux/errno.h>
#include "mmi_charger.h"
/***********************************************************************/
/*******************************FG FUNC*********************************/
/***********************************************************************/

int mmi_fg_get_sdm_skin_temp(struct battery_info_ops *ops)
{
    if (ops != NULL && ops->sdm_skin_temp != NULL)
        return ops->sdm_skin_temp();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_fg_get_sdm_skin_temp);

int mmi_fg_get_cycle_count(struct battery_info_ops *ops)
{
    if (ops != NULL && ops->battery_info_cycle_count != NULL)
        return ops->battery_info_cycle_count();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_fg_get_cycle_count);

int mmi_fg_get_capacity(struct battery_info_ops *ops)
{
    if (ops != NULL && ops->battery_info_capacity != NULL)
        return ops->battery_info_capacity();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_fg_get_capacity);

int mmi_fg_get_health(struct battery_info_ops *ops)
{
    if (ops != NULL && ops->battery_info_health != NULL)
        return ops->battery_info_health();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_fg_get_health);

int mmi_fg_get_voltage(struct battery_info_ops *ops)
{
    if (ops != NULL && ops->battery_info_voltage != NULL)
        return ops->battery_info_voltage();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_fg_get_voltage);

int mmi_fg_get_current_now(struct battery_info_ops *ops)
{
    if (ops != NULL && ops->battery_info_current_now != NULL)
        return ops->battery_info_current_now();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_fg_get_current_now);

int mmi_fg_get_temp(struct battery_info_ops *ops)
{
    if (ops != NULL && ops->battery_info_temp != NULL)
        return ops->battery_info_temp();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_fg_get_temp);

int mmi_fg_get_present(struct battery_info_ops *ops)
{
    if (ops != NULL && ops->battery_info_present != NULL)
        return ops->battery_info_present();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_fg_get_present);
/***********************************************************************/
/*****************************CHARGER FUNC******************************/
/***********************************************************************/
int mmi_charger_get_health(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_health != NULL)
        return ops->charging_info_get_health();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_health);

int mmi_charger_get_usb_type(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_usb_type != NULL)
        return ops->charging_info_get_usb_type();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_usb_type);

int mmi_charger_get_type(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_type != NULL)
        return ops->charging_info_get_type();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_type);

int mmi_charger_get_charger_type(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_charger_type != NULL)
        return ops->charging_info_get_charger_type();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_charger_type);

int mmi_charger_get_online(struct charging_info_ops *ops, bool realtime)
{
    if (ops != NULL && ops->charging_info_get_online != NULL)
        return ops->charging_info_get_online(realtime);
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_online);
int mmi_charger_get_vbus_gd(struct charging_info_ops *ops, bool realtime)
{
    if (ops != NULL && ops->charging_info_get_vbus_gd != NULL)
        return ops->charging_info_get_vbus_gd(realtime);
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_vbus_gd);
int mmi_charger_get_charging_enabled(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_charging_enabled != NULL)
        return ops->charging_info_get_charging_enabled();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_charging_enabled);

int mmi_charger_get_status(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_status != NULL)
        return ops->charging_info_get_status();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_status);

int mmi_charger_set_hvdcp_en(struct charging_info_ops *ops, bool hvdcp_en)
{
    if (ops != NULL && ops->charging_info_set_hvdcp_en != NULL)
        return ops->charging_info_set_hvdcp_en(hvdcp_en);
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_hvdcp_en);

int mmi_charger_set_rerun_apsd(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_set_rerun_apsd != NULL)
        return ops->charging_info_set_rerun_apsd();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_rerun_apsd);

int mmi_charger_set_enable_charger(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_set_enable_charger != NULL)
        return ops->charging_info_set_enable_charger();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_enable_charger);

int mmi_charger_set_disable_charger(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_set_disable_charger != NULL)
        return ops->charging_info_set_disable_charger();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_disable_charger);

int mmi_charger_set_hiz_en(struct charging_info_ops *ops, bool hiz_en)
{
    if (ops != NULL && ops->charging_info_set_hiz_en != NULL)
        return ops->charging_info_set_hiz_en(hiz_en);
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_hiz_en);

int mmi_charger_set_input_curr_lim(struct charging_info_ops *ops, int uA)
{
    if (ops != NULL && ops->charging_info_set_input_curr_lim != NULL)
        return ops->charging_info_set_input_curr_lim(uA);
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_input_curr_lim);

int mmi_charger_set_input_volt_lim(struct charging_info_ops *ops, int uV)
{
    if (ops != NULL && ops->charging_info_set_input_volt_lim != NULL)
        return ops->charging_info_set_input_volt_lim(uV);
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_input_volt_lim);

int mmi_charger_set_ichrg_curr(struct charging_info_ops *ops, int uA)
{
    if (ops != NULL && ops->charging_info_set_ichrg_curr != NULL)
        return ops->charging_info_set_ichrg_curr(uA);
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_ichrg_curr);

int mmi_charger_set_term_curr(struct charging_info_ops *ops, int uA)
{
    if (ops != NULL && ops->charging_info_set_term_curr != NULL)
        return ops->charging_info_set_term_curr(uA);
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_term_curr);

int mmi_charger_set_prechrg_curr(struct charging_info_ops *ops, int uA)
{
    if (ops != NULL && ops->charging_info_set_prechrg_curr != NULL)
        return ops->charging_info_set_prechrg_curr(uA);
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_prechrg_curr);

int mmi_charger_set_chrg_volt(struct charging_info_ops *ops, int uV)
{
    if (ops != NULL && ops->charging_info_set_chrg_volt != NULL)
        return ops->charging_info_set_chrg_volt(uV);
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_chrg_volt);

int mmi_charger_get_detect_is_done(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_detect_is_done != NULL)
        return ops->charging_info_get_detect_is_done();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_detect_is_done);

int mmi_charger_get_input_curr_lim(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_input_curr_lim != NULL)
        return ops->charging_info_get_input_curr_lim();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_input_curr_lim);

int mmi_charger_get_ichrg_curr(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_ichrg_curr != NULL)
        return ops->charging_info_get_ichrg_curr();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_ichrg_curr);

int mmi_charger_get_input_volt_lim(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_input_volt_lim != NULL)
        return ops->charging_info_get_input_volt_lim();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_input_volt_lim);

int mmi_charger_get_charger_output_power(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_charger_output_power != NULL)
        return ops->charging_info_get_charger_output_power();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_charger_output_power);


int mmi_charger_get_charger_state(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_state != NULL)
        return ops->charging_info_get_state();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_charger_state);


int mmi_charger_get_term_curr(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_term_curr != NULL)
        return ops->charging_info_get_term_curr();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_term_curr);
int mmi_charger_get_prechrg_curr(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_prechrg_curr != NULL)
        return ops->charging_info_get_prechrg_curr();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_prechrg_curr);
int mmi_charger_get_chrg_volt(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_chrg_volt != NULL)
        return ops->charging_info_get_chrg_volt();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_chrg_volt);
int mmi_charger_get_is_charging_done(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_is_charging_done != NULL)
        return ops->charging_info_get_is_charging_done();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_get_is_charging_done);


void mmi_charging_info_get_chg_ic_register(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_get_chg_ic_register != NULL)
        ops->charging_info_get_chg_ic_register();
}
EXPORT_SYMBOL(mmi_charging_info_get_chg_ic_register);

int mmi_charger_enable_qc20_hvdcp_9v(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_enable_qc20_hvdcp_9v != NULL)
        return ops->charging_info_enable_qc20_hvdcp_9v();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_enable_qc20_hvdcp_9v);
int mmi_charger_enable_qc20_hvdcp_12v(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_enable_qc20_hvdcp_12v != NULL)
        return ops->charging_info_enable_qc20_hvdcp_12v();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_enable_qc20_hvdcp_12v);
int mmi_charger_enable_qc30_hvdcp(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_enable_qc30_hvdcp != NULL)
        return ops->charging_info_enable_qc30_hvdcp();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_enable_qc30_hvdcp);
int mmi_charger_set_qc30_step_up_vbus(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_set_qc30_step_up_vbus != NULL)
        return ops->charging_info_set_qc30_step_up_vbus();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_qc30_step_up_vbus);

int mmi_charger_set_qc30_step_down_vbus(struct charging_info_ops *ops)
{
    if (ops != NULL && ops->charging_info_set_qc30_step_down_vbus != NULL)
        return ops->charging_info_set_qc30_step_down_vbus();
    return -ENOTSUPP;
}
EXPORT_SYMBOL(mmi_charger_set_qc30_step_down_vbus);