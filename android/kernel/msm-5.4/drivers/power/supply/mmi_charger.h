#ifndef __MMI_CHARGER_H__
#define __MMI_CHARGER_H__

#include <linux/power_supply.h>
#include <linux/extcon-provider.h>
#include <linux/errno.h>

#define CHARGER_DRV_MAX_COUNT          (5)
#define CHARGING_INTERVAL 			(10000000000) //10 senconds
#define INIT_CHARGING_INTERVAL 		(3000000000)
#define DETECT_QC_STATE_NUM 3
#define MIN_CHG_CURR_SEL_THREE(A,B,C) (A<B?A<C?A:C:B<C?B:C)
#define MIN_CHG_CURR_SEL_TWO(A,B) (A<B?A:B)
#define MASTER_CHARGER_CONTROL 0
#define SLAVE_CHARGER_CONTROL 1

/* sw jeita */
#define JIETA_TEMP_T3_THRES  55
#define JIETA_TEMP_T2_THRES  45
#define JIETA_TEMP_T1_THRES  15
#define JIETA_TEMP_T0_THRES  0

#define USB_SDP_CURRENT				500000

#define CHG_CURRENT_MIN				0

#define HVDCP_VINDPM_VOL			8000000
#define HVDCP_INPUT_CURRENT			2000000
#define HVDCP_OUTPUT_CURRENT		3900000
#define MASTER_CHG_INPUT_CURRENT	500000
#define MASTER_CHG_CHG_CURRENT		500000
#define SLAVER_CHG_INPUT_CURRENT	1500000
#define SLAVER_CHG_CHG_CURRENT		3000000

#define HVDCP_MIN_VOL				6500

#define CV_STATUS_VBAT				4400000
#define CV_STATUS_UISOC				85

#define CV_VBAT_MAX					4450000
#define CV_STATUS_UISOC_SOON		75
#define HUAQIN_CHARGE_DRV_VERSION		"001.06291628.dwp.zxm001.zjb001"


#define CV_HIZ_SLAVE_CHG_CURRENT	1500000

#define CC_HIZ_SLAVE_CHG_CURRENT	1000000

#define RECHARGER_VOLTAGE 			4380000
#define THERMAL_CURRENT_MIN			1500000
#define SC_USB_INDPM_CURRENT		450000
#define SC_USB_CHG_CURRENT			420000


enum {
	SGM41542_CHG_IC = 0,
	SC89890H_CHG_IC,
};

enum{
	QC_DETECT_TURE = 0,
	QC_DETECT_FALSE,
	QC_DETECT_ERROR,
};




#define POWER_VOL_LIMIT_MIN 4500000
#define PD_POWER_CURRNET_LIMIT_MIN 3000000
#define PD_POWER_LIMIT 20000000
#define PD_POWER_LIMIT_MAX 24000000



enum{
	NON_REAL_TIME = 0,
	REAL_TIME,
};


struct battery_info_ops {
    char *battery_info_name;

    int (*sdm_skin_temp) (void);

    int (*battery_info_cycle_count) (void);
    int (*battery_info_capacity) (void);
    int (*battery_info_health) (void);
    int (*battery_info_voltage) (void);
    int (*battery_info_current_now) (void);
    int (*battery_info_temp) (void);
    int (*battery_info_present) (void);
};

struct charging_info_ops {
	char *charging_info_name;
	// psy chg
	int (*charging_info_get_health) (void);
	int (*charging_info_get_usb_type) (void);
	int (*charging_info_get_type) (void);
	int (*charging_info_get_charger_type) (void);
	int (*charging_info_get_vbus_gd)(bool realtime);
	int (*charging_info_get_online) (bool realtime);
	int (*charging_info_get_charging_enabled) (void);
	int (*charging_info_get_status) (void);
	// set chg
	int (*charging_info_set_hvdcp_en) (bool set);
	int (*charging_info_set_rerun_apsd) (void);
	int (*charging_info_set_enable_charger) (void);
	int (*charging_info_set_disable_charger) (void);
	int (*charging_info_set_hiz_en) (bool set);
	int (*charging_info_set_input_curr_lim) (int uA);
	int (*charging_info_set_input_volt_lim) (int uV);
	int (*charging_info_set_ichrg_curr) (int uA);
 	int (*charging_info_set_term_curr) (int uA);
	int (*charging_info_set_prechrg_curr) (int uA);
	int (*charging_info_set_chrg_volt) (int uV);
	// get chg
	int (*charging_info_get_detect_is_done) (void);
	int (*charging_info_get_input_curr_lim) (void);
	int (*charging_info_get_ichrg_curr) (void);
	int (*charging_info_get_input_volt_lim) (void);
	int (*charging_info_get_charger_output_power) (void);
	int (*charging_info_get_state) (void);
	int (*charging_info_get_term_curr) (void);
	int (*charging_info_get_prechrg_curr) (void);
	int (*charging_info_get_chrg_volt) (void);
	int (*charging_info_get_is_charging_done) (void);
	void (*charging_info_get_chg_ic_register)(void);
	// qc chg
	int (*charging_info_enable_qc20_hvdcp_9v) (void);
	int (*charging_info_enable_qc20_hvdcp_12v) (void);
	int (*charging_info_enable_qc30_hvdcp) (void);
	int (*charging_info_set_qc30_step_up_vbus) (void);
	int (*charging_info_set_qc30_step_down_vbus) (void);
};

struct charger_data {
	/*for all*/
	int input_current_limit;
	int charging_voltage_limit;
	/*charging*/
	int charging_current_limit;
	/*jeita*/
	int jeita_current_limit;
	/*thermal*/
	int thermal_input_current_limit;
	int thermal_charging_current_limit;
};

struct charger_custom_data {
	/* sw jeita */
	int temp_t3_thres;
	int temp_t2_thres;
	int temp_t1_thres;
	int temp_t0_thres;
};

struct mmi_charger {
	/*driver ops */
	struct charging_info_ops *master_charging_info_drv;
	struct charging_info_ops *slave_charging_info_drv;
	struct battery_info_ops *battery_info_drv;

	/* power supply */
	struct power_supply *mmi_chg_psy;
	struct power_supply *mmi_bat_psy;
	struct power_supply *mmi_usb_psy;

	/* dev power supply*/
	struct power_supply *master_usb;
	struct power_supply *master_charger_psy;
	struct power_supply *slave_charger_psy;
	struct power_supply *fg_psy;

	/* usb extcon */
	struct extcon_dev *extcon;

	/* work*/
	struct work_struct init_work;
	struct delayed_work charger_routine_work;

	struct delayed_work charge_detect_delayed_work;

	struct delayed_work demo_mode_monitor_work;

	/* batt id */
	int batt_id_ohm;
	struct iio_channel *pmk8350_batt_id;
	struct iio_channel *usb_vbus;

	/* system lock */
	spinlock_t slock;
	struct wakeup_source *charger_wakelock;
	struct mutex charger_lock;
	struct mutex fastcharge_status_lock;
	struct mutex pd_lock;

	/* thread related */
	wait_queue_head_t  wait_que;
	bool charger_thread_timeout;
	unsigned int polling_interval;
	bool charger_thread_polling;

	/* alarm timer */
	struct alarm charger_timer;
	struct timespec endtime;
	struct notifier_block pm_notifier;

	/* chg status */
	bool is_qc20_status;
	bool is_qc30_status;
	bool is_pd_status;
	bool is_suspend;
	bool is_can_charging;
	bool charging_enabled_status;
	uint8_t typec_cc_orientation;
	int battery_temp;
	bool can_set_pdcharger_one_time;

	uint8_t schedule_times;


	uint32_t pd_ua;


	uint32_t pd_uv;
	uint32_t max_voltage;
	uint32_t max_current;


	bool phone_pd_status;
	bool charging_node_status;



	/* chg data */
	struct charger_data chg_data;
	struct charger_custom_data jeita_data;
	struct device *dev;

	int irq;
	int vbus_vol;

	const char *usb_model_name;

	/* thermal */
	struct iio_channel *msm_therm_chan;
	int	msm_therm_temp;
	int	thermal_levels;
	int	*thermal_mitigation;
	int	system_temp_level;

	/* notifier */
	struct notifier_block pm_nb;
	bool mmi_suspend_flag;

	/*save charge type*/
	int charge_type;

	/* pd function setup charger cap */
	void (*mmi_setup_charger_powercap_from_pd) (unsigned int mUI);

	int chg_ic_info;
	struct delayed_work qc2_detect_delayed_work;
};

extern int charger_load_status;
extern int battery_load_status;
extern int mmi_get_batt_id_ohm(unsigned int *batt_id_ohm);
extern int charger_driver_add(struct charging_info_ops *charger_driver_info);
extern int battery_driver_add(struct battery_info_ops *battery_driver_info);
extern void mmi_discharger_and_notcharging(int chg_type_name, bool enable);
extern int mmi_charger_set_pd_power_cap(int select_ma, int select_mv);
extern void mmi_charger_do_power_supply_changed(void);

extern void mmi_charger_update_charging_status(void);


extern void mmi_setup_pd_charger_up_input_voltage_current(void);

extern struct mmi_charger* get_mmi_charger(void);
extern struct battery_info_ops *get_cw2217b_ops(void);
extern struct battery_info_ops *get_sm5602_ops(void);
extern struct charging_info_ops *get_sc89890h_master_ops(void);
extern struct charging_info_ops *get_sc89890h_slave_ops(void);
extern struct charging_info_ops *get_sgm4154x_master_ops(void);
extern struct charging_info_ops *get_sgm4154x_slave_ops(void);
/***********************************************************************
                         *FG FUNCTION*
***********************************************************************/

extern int mmi_fg_get_sdm_skin_temp(struct battery_info_ops *ops);

extern int mmi_fg_get_cycle_count(struct battery_info_ops *ops);
extern int mmi_fg_get_capacity(struct battery_info_ops *ops);
extern int mmi_fg_get_health(struct battery_info_ops *ops);
extern int mmi_fg_get_voltage(struct battery_info_ops *ops);
extern int mmi_fg_get_current_now(struct battery_info_ops *ops);
extern int mmi_fg_get_temp(struct battery_info_ops *ops);
extern int mmi_fg_get_present(struct battery_info_ops *ops);
/***********************************************************************
                       *CHARGER FUNCTION*
***********************************************************************/
/********************************PSY CHG********************************/
extern int mmi_charger_get_health(struct charging_info_ops *ops);
extern int mmi_charger_get_usb_type(struct charging_info_ops *ops);
extern int mmi_charger_get_type(struct charging_info_ops *ops);
extern int mmi_charger_get_charger_type(struct charging_info_ops *ops);
extern int mmi_charger_get_online(struct charging_info_ops *ops, bool realtime);
extern int mmi_charger_get_vbus_gd(struct charging_info_ops *ops, bool realtime);
extern int mmi_charger_get_charging_enabled(struct charging_info_ops *ops);
extern int mmi_charger_get_status(struct charging_info_ops *ops);
/********************************SET CHG********************************/
extern int mmi_charger_set_hvdcp_en(struct charging_info_ops *ops, bool hvdcp_en);
extern int mmi_charger_set_rerun_apsd(struct charging_info_ops *ops);
extern int mmi_charger_set_enable_charger(struct charging_info_ops *ops);
extern int mmi_charger_set_disable_charger(struct charging_info_ops *ops);
extern int mmi_charger_set_hiz_en(struct charging_info_ops *ops, bool hiz_enabled);
extern int mmi_charger_set_input_curr_lim(struct charging_info_ops *ops, int uA);
extern int mmi_charger_set_input_volt_lim(struct charging_info_ops *ops, int uV);
extern int mmi_charger_set_ichrg_curr(struct charging_info_ops *ops, int uA);
extern int mmi_charger_set_prechrg_curr(struct charging_info_ops *ops, int uA);
extern int mmi_charger_set_chrg_volt(struct charging_info_ops *ops, int uV);
extern int mmi_charger_set_term_curr(struct charging_info_ops *ops, int uA);
/********************************GET CHG********************************/
extern int mmi_charger_get_detect_is_done(struct charging_info_ops *ops);
extern int mmi_charger_get_input_curr_lim(struct charging_info_ops *ops);
extern int mmi_charger_get_ichrg_curr(struct charging_info_ops *ops);
extern int mmi_charger_get_input_volt_lim(struct charging_info_ops *ops);
extern int mmi_charger_get_charger_output_power(struct charging_info_ops *ops);
extern int mmi_charger_get_term_curr(struct charging_info_ops *ops);
extern int mmi_charger_get_prechrg_curr(struct charging_info_ops *ops);
extern int mmi_charger_get_chrg_volt(struct charging_info_ops *ops);
extern int mmi_charger_get_is_charging_done(struct charging_info_ops *ops);
extern void mmi_charging_info_get_chg_ic_register(struct charging_info_ops *ops);
extern int mmi_charger_get_charger_state(struct charging_info_ops *ops);
/********************************QC CHG********************************/
extern int mmi_charger_enable_qc20_hvdcp_9v(struct charging_info_ops *ops);
extern int mmi_charger_enable_qc20_hvdcp_12v(struct charging_info_ops *ops);
extern int mmi_charger_enable_qc30_hvdcp(struct charging_info_ops *ops);
extern int mmi_charger_set_qc30_step_up_vbus(struct charging_info_ops *ops);
extern int mmi_charger_set_qc30_step_down_vbus(struct charging_info_ops *ops);

#ifdef HQ_NON_GKI
#define USB_INSERT_EVENT 0X1U
#endif

#endif
