#include <linux/module.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/workqueue.h>
#include <linux/i2c.h>
#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/time.h>
#include <linux/slab.h>
#include <linux/version.h>
#include <linux/sizes.h>
#include <linux/iio/consumer.h>
#include <linux/of.h>
#include <linux/of_platform.h>

#include <linux/thermal.h>


#include "debug_log.h"


#include "mmi_charger.h"
#define CW_PROPERTIES "cw2217-bat"
static struct cw_battery *static_cw_bat;
extern int battery_load_status;


#define CWFG_ENABLE_LOG 1 /* CHANGE Customer need to change this for enable/disable log */

#define REG_CHIP_ID             0x00
#define REG_VCELL_H             0x02
#define REG_VCELL_L             0x03
#define REG_SOC_INT             0x04
#define REG_SOC_DECIMAL         0x05
#define REG_TEMP                0x06
#define REG_MODE_CONFIG         0x08
#define REG_GPIO_CONFIG         0x0A
#define REG_SOC_ALERT           0x0B
#define REG_TEMP_MAX            0x0C
#define REG_TEMP_MIN            0x0D
#define REG_CURRENT_H           0x0E
#define REG_CURRENT_L           0x0F
#define REG_T_HOST_H            0xA0
#define REG_T_HOST_L            0xA1
#define REG_USER_CONF           0xA2
#define REG_CYCLE_H             0xA4
#define REG_CYCLE_L             0xA5
#define REG_SOH                 0xA6
#define REG_IC_STATE            0xA7
#define REG_STB_CUR_H           0xA8
#define REG_STB_CUR_L           0xA9
#define REG_FW_VERSION          0xAB
#define REG_BAT_PROFILE         0x10

#define CONFIG_MODE_RESTART     0x30
#define CONFIG_MODE_ACTIVE      0x00
#define CONFIG_MODE_SLEEP       0xF0
#define CONFIG_UPDATE_FLG       0x80
#define IC_VCHIP_ID             0xA0
#define IC_READY_MARK           0x0C

#define GPIO_ENABLE_MIN_TEMP    0
#define GPIO_ENABLE_MAX_TEMP    0
#define GPIO_ENABLE_SOC_CHANGE  0
#define GPIO_SOC_IRQ_VALUE      0x0    /* 0x7F */
#define DEFINED_MAX_TEMP        45
#define DEFINED_MIN_TEMP        0

#define CWFG_NAME               "cw2217"
#define SIZE_OF_PROFILE         80
#define USER_RSENSE             5

#define queue_delayed_work_time  10000
#define queue_start_work_time    50

#define CW_REG_WORD             2
#define CW_REG_BYTE             1
#define CW_REG_BYTE_BITS        8
#define CW_SLEEP_1MS            1
#define CW_SLEEP_20MS           20
#define CW_SLEEP_10MS           10
#define CW_VOL_MAGIC_PART1      5
#define CW_VOL_MAGIC_PART2      16
#define CW_UI_FULL              100
#define CW_SOC_MAGIC_BASE       256
#define CW_SOC_MAGIC_100        100
#define CW_TEMP_MAGIC_PART1     10
#define CW_TEMP_MAGIC_PART2     2
#define CW_TEMP_MAGIC_PART3     400
#define COMPLEMENT_CODE_U16     0x8000
#define CW_CUR_MAGIC_PART1      160
#define CW_CUR_MAGIC_PART2      100
#define CW_STB_CUR_MAGIC_PART3  16
#define CW_SLEEP_100MS          100
#define CW_SLEEP_200MS          200
#define CW_SLEEP_COUNTS         50
#define CW_TRUE                 1
#define CW_RETRY_COUNT          3
#define CW_VOL_UNIT             1000
#define CW_CYCLE_MAGIC          16

#define CW2217_NOT_ACTIVE          1
#define CW2217_PROFILE_NOT_READY   2
#define CW2217_PROFILE_NEED_UPDATE 3

#define cw_printk(fmt, arg...)                                                 \
	{                                                                          \
		if (CWFG_ENABLE_LOG)                                                   \
			printk("FG_CW2217 : %s-%d : " fmt, __FUNCTION__ ,__LINE__,##arg);  \
		else {}                                                                \
	}

/***************feng hua 4900mah profile start**************/
static unsigned char config_fh_profile_info[SIZE_OF_PROFILE] = {
	0X5A,0X00,0X00,0X00,0X00,0X00,0X00,0X00,
	0XA0,0XAB,0XC4,0XD0,0XBF,0XBF,0X97,0X56,
	0X36,0XFF,0XFF,0XCF,0XB6,0X93,0X82,0X6C,
	0X5E,0X57,0X4F,0X8C,0XE4,0XDE,0X6A,0XCA,
	0XC6,0XCA,0XD4,0XD8,0XD7,0XD6,0XD3,0XCF,
	0XCE,0XCB,0XCE,0XB6,0X9F,0X92,0X89,0X7F,
	0X71,0X6A,0X79,0X91,0XA5,0X85,0X65,0X79,
	0X20,0X00,0XAB,0X10,0X00,0XA0,0X55,0X00,
	0X00,0X00,0X64,0X25,0XC3,0X44,0X00,0X00,
	0X00,0X00,0X00,0X00,0X00,0X00,0X00,0XA8,
};
/***************feng hua 4900mah profile end**************/

/***************ATL 4900mah profile start**************/
static unsigned char config_atl_profile_info[SIZE_OF_PROFILE] = {
	0X5A,0X00,0X00,0X00,0X00,0X00,0X00,0X00,
	0XA0,0XB7,0XBC,0XCD,0XC2,0XBB,0XA5,0X68,
	0X3E,0XFF,0XFF,0XDC,0X9C,0X87,0X6F,0X5C,
	0X53,0X4F,0X4B,0X81,0XDA,0XDE,0XBC,0XDE,
	0XD6,0XCF,0XD5,0XD6,0XD5,0XD2,0XCF,0XCB,
	0XC7,0XC5,0XCA,0XBF,0X9C,0X91,0X86,0X7C,
	0X6B,0X68,0X78,0X8F,0XA7,0X92,0X5C,0X6A,
	0X20,0X00,0XAB,0X10,0X00,0XA0,0X5D,0X00,
	0X00,0X00,0X64,0X21,0XC3,0X53,0X00,0X00,
	0X00,0X00,0X00,0X00,0X00,0X00,0X00,0X5B,
};

/***************ATL 4900mah profile end****************/


enum {
        RESISTANCE_ID = 0,
};
ssize_t cw_bat_show_attrs(struct device *dev,
                                struct device_attribute *attr, char *buf);

ssize_t cw_bat_store_attrs(struct device *dev,
                                struct device_attribute *attr, const char *buf, size_t count);
#define CW_BAT_ATTR(_name)                              \
{                                                                           \
        .attr = {.name = #_name, .mode = 0644},     \
        .show = cw_bat_show_attrs,                      \
        .store = cw_bat_store_attrs,                        \
}


struct cw_battery {
	struct i2c_client *client;

	struct workqueue_struct *cwfg_workqueue;
	struct delayed_work battery_delay_work;

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 1, 0)
	struct power_supply cw_bat;
#else
	struct power_supply *cw_bat;
#endif
	int  chip_id;
	int  voltage;
	int  ic_soc_h;
	int  ic_soc_l;
	int  ui_soc;
	int  temp;
	long cw_current;
	int  cycle;
	int  soh;
	int  fw_version;

	struct iio_channel *pmk8350_batt_id;
	int batt_id_ohm;


	struct mutex i2c_rw_lock; /* I2C Read/Write Lock */

#if 0
	long stb_current;
#endif


	int batt_ui;
	struct power_supply *batt_psy;
	struct timespec	 last_soc_change_time;


	int sdm_temp;

};

/* CW2217 iic read function */


extern int cw2217_get_batt_id_ohm(unsigned int *batt_id_ohm);
extern int cw2217_get_iio_channel(struct cw_battery *cw_bat, const char *propname,
					struct iio_channel **chan);


static int cw2217_update_batt_readings(struct cw_battery *cw_bat)
{
	int ret = 0;

	ret = cw2217_get_batt_id_ohm(&cw_bat->batt_id_ohm);
	if (ret < 0)
		cw_printk("[ ADC ] get batt_id_ohm error ,ret = %d\n", ret);

	//CW2217_LOGD("BATT_ID: %d\n", cw_bat->batt_id_ohm);

	return ret;

}

/* add adc begin */
int cw2217_parse_dt_adc_channels(struct cw_battery *cw_bat)
{
	int ret = 0;

	ret = cw2217_get_iio_channel(cw_bat, "pmk8350_batt_id", &cw_bat->pmk8350_batt_id);
	if (ret < 0) {
		cw_printk("ERROR:Failed to parse adc channel %s;rc = %d\n", "pmk8350_batt_id", ret);
		return ret;
	} else {
		CW2217_LOGD("pmk8350_batt_id = %x\n", cw_bat->pmk8350_batt_id);
	}

	return 0;
}
/* add adc end */

/*   add get usb_conn_therm end */
int cw2217_get_iio_channel(struct cw_battery *cw_bat, const char *propname,
					struct iio_channel **chan)
{
	int ret = 0;

	CW2217_LOGD("of_node = %s\n", cw_bat->client->dev.of_node->name);

	ret = of_property_match_string(cw_bat->client->dev.of_node,
					"io-channel-names", propname);
	if (ret < 0) {
		pr_err("cw2217-cw_bat: %s: iio chan pase dtsi error  ret = %d\n", __func__, ret);
		return ret;
	}
	*chan = iio_channel_get(&cw_bat->client->dev, propname);
	if (IS_ERR(*chan)) {
		ret = PTR_ERR(*chan);
		if (ret != -EPROBE_DEFER)
			pr_err("cw2217-cw_bat: %s: %s channel unavailable, %d\n", __func__, propname, ret);
		*chan = NULL;
	}
	return ret;
}

/*  add get batt_id  begin*/
#define BID_RPULL_OHM		100000
#define BID_VREF_MV			1600

int cw2217_get_batt_id_ohm(unsigned int *batt_id_ohm)
{
	int ret, batt_id_mv;
	static int batt_id_adc;
	int64_t denom;
	struct cw_battery *cw_bat = static_cw_bat;

	if (cw_bat == NULL || cw_bat->pmk8350_batt_id == NULL) {
		pr_err("cw2217-cw_bat: %s: static cw_bat fail | cw_bat->pmk8350_batt_id is NULL", __func__);
		return -EINVAL;
	}

	/* Read battery-id */
	ret = iio_read_channel_processed(cw_bat->pmk8350_batt_id, &batt_id_mv);
	if (ret < 0) {
		pr_err("cw2217-cw_bat: %s: Failed to read BATT_ID over ADC, ret=%d\n", __func__, ret);
		return ret;
	}
	//CW2217_LOGD("read batt_id_mv =%d\n", batt_id_mv);

	batt_id_adc = batt_id_mv;

	// get_hardware_info_data(HWID_BATERY_ID, "SNYSCA6");
	// get_hardware_info_data(HWID_BATERY_ID_ADC, &batt_id_adc);
	// pr_info("cw2217-charger: %s: read BATT_ID_ADC = %d\n", __func__, batt_id_adc);

	batt_id_mv = div_s64(batt_id_mv, 1000);
	if (batt_id_mv == 0) {
		pr_err("cw2217-cw_bat: %s: batt_id_mv = 0 from ADC\n", __func__);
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
EXPORT_SYMBOL_GPL(cw2217_get_batt_id_ohm);


static int cw_read(struct i2c_client *client, unsigned char reg, unsigned char buf[])
{
	int ret;

	mutex_lock(&static_cw_bat->i2c_rw_lock);
	ret = i2c_smbus_read_i2c_block_data( client, reg, CW_REG_BYTE, buf);
	mutex_unlock(&static_cw_bat->i2c_rw_lock);

	if (ret < 0)
		printk("IIC error %d\n", ret);

	return ret;
}

/* CW2217 iic write function */
static int cw_write(struct i2c_client *client, unsigned char reg, unsigned char const buf[])
{
	int ret;

	mutex_lock(&static_cw_bat->i2c_rw_lock);
	ret = i2c_smbus_write_i2c_block_data( client, reg, CW_REG_BYTE, &buf[0] );
	mutex_unlock(&static_cw_bat->i2c_rw_lock);

	if (ret < 0)
		printk("IIC error %d\n", ret);

	return ret;
}

/* CW2217 iic read word function */
static int cw_read_word(struct i2c_client *client, unsigned char reg, unsigned char buf[])
{
	int ret;
	unsigned char reg_val[CW_REG_WORD] = { 0, 0 };
	unsigned int temp_val_buff;
	unsigned int temp_val_second;

	msleep(CW_SLEEP_1MS);

	mutex_lock(&static_cw_bat->i2c_rw_lock);
	ret = i2c_smbus_read_i2c_block_data( client, reg, CW_REG_WORD, reg_val );
	mutex_unlock(&static_cw_bat->i2c_rw_lock);
	if (ret < 0)
		printk("IIC error %d\n", ret);
	temp_val_buff = (reg_val[0] << CW_REG_BYTE_BITS) + reg_val[1];

	msleep(CW_SLEEP_1MS);
	mutex_lock(&static_cw_bat->i2c_rw_lock);
	ret = i2c_smbus_read_i2c_block_data( client, reg, CW_REG_WORD, reg_val );
	mutex_unlock(&static_cw_bat->i2c_rw_lock);
	if (ret < 0)
		printk("IIC error %d\n", ret);
	temp_val_second = (reg_val[0] << CW_REG_BYTE_BITS) + reg_val[1];

	if (temp_val_buff != temp_val_second) {
		msleep(CW_SLEEP_1MS);
		mutex_lock(&static_cw_bat->i2c_rw_lock);
		ret = i2c_smbus_read_i2c_block_data( client, reg, CW_REG_WORD, reg_val );
		mutex_unlock(&static_cw_bat->i2c_rw_lock);

		if (ret < 0)
			printk("IIC error %d\n", ret);
		temp_val_buff = (reg_val[0] << CW_REG_BYTE_BITS) + reg_val[1];
	}

	buf[0] = reg_val[0];
	buf[1] = reg_val[1];

	return ret;
}

/* CW2217 iic write profile function */
static int cw_write_profile(struct i2c_client *client, unsigned char const buf[])
{
	int ret;
	int i;

	for (i = 0; i < SIZE_OF_PROFILE; i++) {
		ret = cw_write(client, REG_BAT_PROFILE + i, &buf[i]);
		if (ret < 0) {
			printk("IIC error %d\n", ret);
			return ret;
		}
	}

	return ret;
}

/* 
 * CW2217 Active function 
 * The CONFIG register is used for the host MCU to configure the fuel gauge IC. The default value is 0xF0,
 * SLEEP and RESTART bits are set. To power up the IC, the host MCU needs to write 0x30 to exit shutdown
 * mode, and then write 0x00 to restart the gauge to enter active mode. To reset the IC, the host MCU needs
 * to write 0xF0, 0x30 and 0x00 in sequence to this register to complete the restart procedure. The CW2217B
 * will reload relevant parameters and settings and restart SOC calculation. Note that the SOC may be a
 * different value after reset operation since it is a brand-new calculation based on the latest battery status.
 * CONFIG [3:0] is reserved. Don't do any operation with it.
 */
static int cw2217_active(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val = CONFIG_MODE_RESTART;

	CW2217_LOGD("\n");

	ret = cw_write(cw_bat->client, REG_MODE_CONFIG, &reg_val);
	if (ret < 0)
		return ret;
	msleep(CW_SLEEP_20MS);  /* Here delay must >= 20 ms */

	reg_val = CONFIG_MODE_ACTIVE;
	ret = cw_write(cw_bat->client, REG_MODE_CONFIG, &reg_val);
	if (ret < 0)
		return ret;
	msleep(CW_SLEEP_10MS);

	return 0;
}

/* 
 * CW2217 Sleep function 
 * The CONFIG register is used for the host MCU to configure the fuel gauge IC. The default value is 0xF0,
 * SLEEP and RESTART bits are set. To power up the IC, the host MCU needs to write 0x30 to exit shutdown
 * mode, and then write 0x00 to restart the gauge to enter active mode. To reset the IC, the host MCU needs
 * to write 0xF0, 0x30 and 0x00 in sequence to this register to complete the restart procedure. The CW2217B
 * will reload relevant parameters and settings and restart SOC calculation. Note that the SOC may be a
 * different value after reset operation since it is a brand-new calculation based on the latest battery status.
 * CONFIG [3:0] is reserved. Don't do any operation with it.
 */
static int cw2217_sleep(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val = CONFIG_MODE_RESTART;

	CW2217_LOGD("\n");

	ret = cw_write(cw_bat->client, REG_MODE_CONFIG, &reg_val);
	if (ret < 0)
		return ret;
	msleep(CW_SLEEP_20MS);  /* Here delay must >= 20 ms */

	reg_val = CONFIG_MODE_SLEEP;
	ret = cw_write(cw_bat->client, REG_MODE_CONFIG, &reg_val);
	if (ret < 0)
		return ret;
	msleep(CW_SLEEP_10MS);

	return 0;
}


static int fg_get_sdm_skin_temp(struct cw_battery *cw_bat)
{
	struct thermal_zone_device *board_therm;
	int ret, temp = 0;
	static int last_sdm_temp = 20000;
	static int temp_change_flag = 0;

	board_therm = thermal_zone_get_zone_by_name("sdm-skin-therm-usr");

	if(!IS_ERR(board_therm)){
	    ret = thermal_zone_get_temp(board_therm, &temp);
	    pr_err("zxmtest %s, tz=%s, temp=%d \n", __func__, board_therm->type, temp);
	}
	cw_bat->sdm_temp = temp;

	if((temp > last_sdm_temp) && (temp > 53000) && (temp_change_flag == 0)){
		temp_change_flag = 1;
		power_supply_changed(cw_bat->cw_bat);
	}
	if((temp < last_sdm_temp) && (temp < 51000) && (temp_change_flag == 1)){
		temp_change_flag = 0;
		power_supply_changed(cw_bat->cw_bat);
	}

	last_sdm_temp = temp;

	return temp;
}


/*
 * The 0x00 register is an UNSIGNED 8bit read-only register. Its value is fixed to 0xA0 in shutdown
 * mode and active mode.
 */

 #define READ_ID_MAX 5
static int cw_get_chip_id(struct cw_battery *cw_bat)
{
	int ret,i;
	unsigned char reg_val;
	int chip_id;
	for(i = 0; i< READ_ID_MAX; i++)
	{
		ret = cw_read(cw_bat->client, REG_CHIP_ID, &reg_val);
		if(ret == 1)
			break;
		else if (ret < 0)
			pr_err("Failed to read %d DEVICE_ID, ret = %d\n", i, ret);
		if(i == (READ_ID_MAX -1))
			return ret;
		msleep(CW_SLEEP_1MS);
	}

	chip_id = reg_val;  /* This value must be 0xA0! */
	CW2217_LOGD("chip_id = %d\n", chip_id);
	cw_bat->chip_id = chip_id;

	return 0;
}


/*
 * The VCELL register(0x02 0x03) is an UNSIGNED 14bit read-only register that updates the battery voltage continuously.
 * Battery voltage is measured between the VCELL pin and VSS pin, which is the ground reference. A 14bit
 * sigma-delta A/D converter is used and the voltage resolution is 312.5uV. (0.3125mV is *5/16)
 */
static int cw_get_voltage(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val[CW_REG_WORD] = {0 , 0};
	unsigned int voltage;

	ret = cw_read_word(cw_bat->client, REG_VCELL_H, reg_val);
	if (ret < 0)
		return ret;
	voltage = (reg_val[0] << CW_REG_BYTE_BITS) + reg_val[1];
	voltage = voltage  * CW_VOL_MAGIC_PART1 / CW_VOL_MAGIC_PART2;
	cw_bat->voltage = voltage;

	return 0;
}

/*
 * The SOC register(0x04 0x05) is an UNSIGNED 16bit read-only register that indicates the SOC of the battery. The
 * SOC shows in % format, which means how much percent of the battery's total available capacity is
 * remaining in the battery now. The SOC can intrinsically adjust itself to cater to the change of battery status,
 * including load, temperature and aging etc.
 * The high byte(0x04) contains the SOC in 1% unit which can be directly used if this resolution is good
 * enough for the application. The low byte(0x05) provides more accurate fractional part of the SOC and its
 * LSB is (1/256) %.
 */
static int cw_get_capacity(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val[CW_REG_WORD] = { 0, 0 };
	int ui_100 = CW_UI_FULL;
	int soc_h;
	int soc_l;
	int ui_soc;
	int remainder;

	ret = cw_read_word(cw_bat->client, REG_SOC_INT, reg_val);
	if (ret < 0)
		return ret;
	soc_h = reg_val[0];
	soc_l = reg_val[1];
	ui_soc = ((soc_h * CW_SOC_MAGIC_BASE + soc_l) * CW_SOC_MAGIC_100)/ (ui_100 * CW_SOC_MAGIC_BASE);
	remainder = (((soc_h * CW_SOC_MAGIC_BASE + soc_l) * CW_SOC_MAGIC_100 * CW_SOC_MAGIC_100) / (ui_100 * CW_SOC_MAGIC_BASE)) % CW_SOC_MAGIC_100;
	if (ui_soc >= CW_SOC_MAGIC_100){
		//CW2217_LOGD("CW2015[%d]: UI_SOC = %d larger 100!!!!\n", __LINE__, ui_soc);
		ui_soc = CW_SOC_MAGIC_100;
	}
	cw_bat->ic_soc_h = soc_h;
	cw_bat->ic_soc_l = soc_l;
	cw_bat->ui_soc = ui_soc;

		//CW2217_LOGD("Battery soc : %d\n", cw_bat->ui_soc );

	return 0;
}




#define SOC_THRESHOLD			80 //SOC
#define DISCHARGE_CURRENT		(-25)//-25 //mA


static int get_battery_status(struct cw_battery *cw_bat)
{
	union power_supply_propval ret = {0,};
	int rc;

	if (cw_bat->batt_psy == NULL)
		cw_bat->batt_psy = power_supply_get_by_name("battery");

	if (!cw_bat->batt_psy) {
		/* Default to false if the battery power supply is not registered. */
		return POWER_SUPPLY_STATUS_UNKNOWN;
	}

		/* if battery has been registered, use the status property */
	rc = power_supply_get_property(cw_bat->batt_psy,
				POWER_SUPPLY_PROP_STATUS, &ret);
	if (rc) {
		pr_err("Battery does not export status: %d\n", rc);
		return POWER_SUPPLY_STATUS_UNKNOWN;
	}
	return ret.intval;
}

static inline void get_monotonic_boottime(struct timespec *ts)
{
        *ts = ktime_to_timespec(ktime_get_boottime());
}

static int calculate_delta_time(struct timespec *time_stamp, int *delta_time_s)
{
	struct timespec now_time;

	/* default to delta time = 0 if anything fails */
	*delta_time_s = 0;

	get_monotonic_boottime(&now_time);
	*delta_time_s = (now_time.tv_sec - time_stamp->tv_sec);

	/* remember this time */
	*time_stamp = now_time;
	return 0;
}

static void cw2217_soc_force_to_full(struct cw_battery *cw_bat)
{
	int charging_status;
	int delta_time = 0;
	static int change_soc = 0;
	int soc_changed;
	int time_since_last_change_sec;
	struct timespec last_change_time = cw_bat->last_soc_change_time;
	static int last_batt_soc = 0;
	static int last_batt_soc1 = 0;


	static int last_ui_soc = 0;
	static unsigned char aaa[1];
	unsigned char reg_val;
	int ret = 0;
	static int first_flag = 0;
	static int retry = 0;

	if(cw_bat->ui_soc < 0) return;

	if(first_flag == 0){
		ret = cw_read(cw_bat->client, REG_USER_CONF, &reg_val);
		if (ret < 0){
			CW2217_LOGE("last_batt_soc read fail !\n");
			if(retry >= 2){
				aaa[0] = cw_bat->ui_soc;
				ret = cw_write(cw_bat->client, REG_USER_CONF, &aaa[0]);
			}
			retry ++;
		}else{
			last_batt_soc = reg_val;
			first_flag ++;
		}

		CW2217_LOGE("soc_a:%d\n", last_batt_soc);
	}


	calculate_delta_time(&last_change_time, &time_since_last_change_sec);
	charging_status = get_battery_status(cw_bat);

	if(cw_bat->cw_current > 0)
		delta_time = time_since_last_change_sec / 240;   //240s
	else
		delta_time = time_since_last_change_sec / 60;   //60s

	if (delta_time < 0)
		delta_time = 0;

	soc_changed = min(1, delta_time);

	CW2217_LOGD("Battery soc: %d, last_batt_soc:%d, time:%d, soc_changed:%d, charging_status:%d\n", cw_bat->ui_soc, last_batt_soc, time_since_last_change_sec,soc_changed, charging_status);


		if ((last_batt_soc == CW_UI_FULL) && ((charging_status == 4) || (cw_bat->cw_current >= 0))){  //full
			last_batt_soc = last_batt_soc1 =CW_UI_FULL;
			cw_bat->last_soc_change_time = last_change_time;
			/*
		}else if((last_batt_soc == CW_UI_FULL) && (cw_bat->cw_current >= 0) ){  //recharge
			last_batt_soc = last_batt_soc1 =CW_UI_FULL;
			cw_bat->last_soc_change_time = last_change_time;
			*/
		}else if ((cw_bat->ui_soc < last_batt_soc) && (cw_bat->ui_soc >= SOC_THRESHOLD) && (cw_bat->cw_current > 0)){ //plug out usb,  then plug in
			last_batt_soc = last_batt_soc + soc_changed;  //240s

			if(last_batt_soc1 != last_batt_soc){
				change_soc = 1;
			}
			last_batt_soc1 = last_batt_soc;
		}else if((cw_bat->ui_soc < last_batt_soc) && (cw_bat->ui_soc >= SOC_THRESHOLD)){ //discharge or recharge but current in < out
			if((cw_bat->cw_current< DISCHARGE_CURRENT) || ((cw_bat->cw_current <= 0) && (charging_status == 1))){
				last_batt_soc = last_batt_soc - soc_changed; //60s

				if(last_batt_soc1 != last_batt_soc){
					change_soc = 1;
				}
				last_batt_soc1 = last_batt_soc;
			}else{
				cw_bat->last_soc_change_time = last_change_time;
				CW2217_LOGD("system deep suspend, soc stable .\n");
			}
		}else{
			last_batt_soc = cw_bat->ui_soc;
			cw_bat->last_soc_change_time = last_change_time;
		}


	if (last_batt_soc > CW_UI_FULL)
		last_batt_soc = CW_UI_FULL;
	else if (last_batt_soc < 0)
		last_batt_soc = 0;

	if((last_batt_soc != cw_bat->ui_soc) && (change_soc == 1)){
		cw_bat->last_soc_change_time = last_change_time;
		change_soc = 0;
	}

	cw_bat->batt_ui = last_batt_soc;


	if(first_flag != 0){
		if (last_batt_soc != last_ui_soc){
			aaa[0] = last_batt_soc;
			ret = cw_write(cw_bat->client, REG_USER_CONF, &aaa[0]);
			last_ui_soc = last_batt_soc;
		}
	}

}


/*
 * The TEMP register is an UNSIGNED 8bit read only register. 
 * It reports the real-time battery temperature
 * measured at TS pin. The scope is from -40 to 87.5 degrees Celsius, 
 * LSB is 0.5 degree Celsius. TEMP(C) = - 40 + Value(0x06 Reg) / 2 
 */
static int cw_get_temp(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val;
	int temp;

	ret = cw_read(cw_bat->client, REG_TEMP, &reg_val);
	if (ret < 0)
		return ret;

	temp = (int)reg_val * CW_TEMP_MAGIC_PART1 / CW_TEMP_MAGIC_PART2 - CW_TEMP_MAGIC_PART3;
	cw_bat->temp = temp;

	return 0;
}

/* get complement code function, unsigned short must be U16 */
static long get_complement_code(unsigned short raw_code)
{
	long complement_code;
	int dir;

	if (0 != (raw_code & COMPLEMENT_CODE_U16)){
		dir = -1;
		raw_code =  (~raw_code) + 1;
	} else {
		dir = 1;
	}
	complement_code = (long)raw_code * dir;

	return complement_code;
}

/*
 * CURRENT is a SIGNED 16bit register(0x0E 0x0F) that reports current A/D converter result of the voltage across the
 * current sense resistor, 10mohm typical. The result is stored as a two's complement value to show positive
 * and negative current. Voltages outside the minimum and maximum register values are reported as the
 * minimum or maximum value.
 * The register value should be divided by the sense resistance to convert to amperes. The value of the
 * sense resistor determines the resolution and the full-scale range of the current readings. The LSB of 0x0F
 * is (52.4/32768)uV. 
 * The default value is 0x0000, stands for 0mA. 0x7FFF stands for the maximum charging current and 0x8001 stands for
 * the maximum discharging current.
 */
static int cw_get_current(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val[CW_REG_WORD] = {0 , 0};
	long cw_current;
	unsigned short current_reg;  /* unsigned short must u16 */

	ret = cw_read_word(cw_bat->client, REG_CURRENT_H, reg_val);
	if (ret < 0)
		return ret;

	current_reg = (reg_val[0] << CW_REG_BYTE_BITS) + reg_val[1];
	cw_current = get_complement_code(current_reg);
	cw_current = cw_current  * CW_CUR_MAGIC_PART1 / USER_RSENSE / CW_CUR_MAGIC_PART2;
	cw_bat->cw_current = cw_current;

	return 0;
}

/*
 * CYCLECNT is an UNSIGNED 16bit register(0xA4 0xA5) that counts cycle life of the battery. The LSB of 0xA5 stands
 * for 1/16 cycle. This register will be clear after enters shutdown mode
 */
static int cw_get_cycle_count(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val[CW_REG_WORD] = {0, 0};
	int cycle;

	ret = cw_read_word(cw_bat->client, REG_CYCLE_H, reg_val);
	if (ret < 0)
		return ret;

	cycle = (reg_val[0] << CW_REG_BYTE_BITS) + reg_val[1];
	cw_bat->cycle = cycle / CW_CYCLE_MAGIC;

	return 0;
}

/*
 * SOH (State of Health) is an UNSIGNED 8bit register(0xA6) that represents the level of battery aging by tracking
 * battery internal impedance increment. When the device enters active mode, this register refresh to 0x64
 * by default. Its range is 0x00 to 0x64, indicating 0 to 100%. This register will be clear after enters shutdown
 * mode.
 */
static int cw_get_soh(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val;
	int soh;

	ret = cw_read(cw_bat->client, REG_SOH, &reg_val);
	if (ret < 0)
		return ret;

	soh = reg_val;
	cw_bat->soh = soh;

	return 0;
}

#if 0
static int cw_get_stb_current(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val[CW_REG_WORD] = {0 , 0};
	long stb_current;
	unsigned short stb_current_reg;  /*unsigned short must u16*/

	ret = cw_read_word(cw_bat->client, REG_STB_CUR_H, reg_val);
	if (ret < 0)
		return ret;

	stb_current_reg = (reg_val[0] << CW_REG_BYTE_BITS) + reg_val[1];
	stb_current = get_complement_code(STB_current_reg);
	stb_current = stb_current  * CW_CUR_MAGIC_PART1 / CW_STB_CUR_MAGIC_PART3 / USER_RSENSE / CW_CUR_MAGIC_PART2;
	cw_bat->stb_current = stb_current;

	return 0;
}
#endif

/*
 * FW_VERSION register reports the firmware (FW) running in the chip. It is fixed to 0x00 when the chip is
 * in shutdown mode. When in active mode, Bit [7:6] are fixed to '01', which stand for the CW2217B and Bit
 * [5:0] stand for the FW version running in the chip. Note that the FW version is subject to update and contact
 * sales office for confirmation when necessary.
*/
static int cw_get_fw_version(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val;
	int fw_version;

	ret = cw_read(cw_bat->client, REG_FW_VERSION, &reg_val);
	if (ret < 0)
		return ret;

	fw_version = reg_val; 
	cw_bat->fw_version = fw_version;

	return 0;
}

static int cw_update_data(struct cw_battery *cw_bat)
{
	int ret = 0;

	ret += cw_get_voltage(cw_bat);
	if(ret < 0)
		return 0;

	ret += cw_get_capacity(cw_bat);
	ret += cw_get_temp(cw_bat);
	ret += cw_get_current(cw_bat);
	ret += cw_get_cycle_count(cw_bat);
	ret += cw_get_soh(cw_bat);

	cw2217_soc_force_to_full(cw_bat);

	CW2217_LOGE("vol = %d  current = %ld soc = %d soc_ui:%d  temp = %d\n",
		cw_bat->voltage, cw_bat->cw_current, cw_bat->ui_soc, cw_bat->batt_ui, cw_bat->temp);

	return ret;
}


static int get_cw_battery_present(void)
{
	return(static_cw_bat->voltage <= 0 ? 0 : 1);
}

static int get_cw_battery_temp(void)
{
	return(static_cw_bat->temp);
}

static int get_sdm_skin_temp(void)
{
	return(static_cw_bat->sdm_temp);
}

static int get_cw_battery_cycle_count(void)
{
	return(static_cw_bat->cycle);
}

static int get_cw_battery_capacity(void)
{
	return (static_cw_bat->batt_ui);
}

static int get_cw_battery_health(void)
{
	static int val;


	if(static_cw_bat->temp < 0)
		val = POWER_SUPPLY_HEALTH_COLD;
	else if(static_cw_bat->temp < 150)
		val = POWER_SUPPLY_HEALTH_COOL;
	else if(static_cw_bat->temp < 450)
		val = POWER_SUPPLY_HEALTH_GOOD;
	else if(static_cw_bat->temp < 550)
		val = POWER_SUPPLY_HEALTH_WARM;
	else
		val = POWER_SUPPLY_HEALTH_HOT;


	return val;
}

static int get_cw_battery_voltage(void)
{
	return (static_cw_bat->voltage * CW_VOL_UNIT);
}

static int get_cw_battery_current_now(void)
{
	return (static_cw_bat->cw_current);
}

static struct battery_info_ops cw_battery_info_driver = {
	.battery_info_name = CW_PROPERTIES,

	.sdm_skin_temp = get_sdm_skin_temp,

	.battery_info_cycle_count = get_cw_battery_cycle_count,
	.battery_info_capacity = get_cw_battery_capacity,
	.battery_info_health= get_cw_battery_health,
	.battery_info_voltage = get_cw_battery_voltage,
	.battery_info_current_now = get_cw_battery_current_now,
	.battery_info_temp = get_cw_battery_temp,
	.battery_info_present = get_cw_battery_present
};


static int cw_init_data(struct cw_battery *cw_bat)
{
	int ret = 0;

	ret += cw_get_chip_id(cw_bat);
	ret += cw_get_voltage(cw_bat);
	ret += cw_get_capacity(cw_bat);
	ret += cw_get_temp(cw_bat);
	ret += cw_get_current(cw_bat);
	ret += cw_get_cycle_count(cw_bat);
	ret += cw_get_soh(cw_bat);
	ret += cw_get_fw_version(cw_bat);
	CW2217_LOGD("chip_id = %d vol = %d  cur = %ld cap = %d temp = %d  fw_version = %d\n", 
		cw_bat->chip_id, cw_bat->voltage, cw_bat->cw_current, cw_bat->ui_soc, cw_bat->temp, cw_bat->fw_version);

	return ret;
}

/*CW2217 update profile function, Often called during initialization*/
static int cw_config_start_ic(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val;
	int count = 0;

	ret = cw2217_sleep(cw_bat);
	if (ret < 0)
		return ret;	

	/* update new battery info */
	if(cw_bat->batt_id_ohm < 30000 && cw_bat->batt_id_ohm > 20000)
	{
		ret = cw_write_profile(cw_bat->client, config_atl_profile_info);
		CW2217_LOGD("load atl profile...");
	}
	if(cw_bat->batt_id_ohm < 50000 && cw_bat->batt_id_ohm > 32000)
	{
		ret = cw_write_profile(cw_bat->client, config_fh_profile_info);
		CW2217_LOGD("load fh profile...");
	}
	if (ret < 0)
		return ret;

	/* set UPDATE_FLAG AND SOC INTTERRUP VALUE*/
	reg_val = CONFIG_UPDATE_FLG | GPIO_SOC_IRQ_VALUE;   
	ret = cw_write(cw_bat->client, REG_SOC_ALERT, &reg_val);
	if (ret < 0)
		return ret;

	/*close all interruptes*/
	reg_val = 0; 
	ret = cw_write(cw_bat->client, REG_GPIO_CONFIG, &reg_val); 
	if (ret < 0)
		return ret;

	ret = cw2217_active(cw_bat);
	if (ret < 0) 
		return ret;

	while (CW_TRUE) {
		msleep(CW_SLEEP_100MS);
		cw_read(cw_bat->client, REG_IC_STATE, &reg_val);
		if (IC_READY_MARK == (reg_val & IC_READY_MARK))
			break;
		count++;
		if (count >= CW_SLEEP_COUNTS) {
			cw2217_sleep(cw_bat);
			return -1;
		}
	}

	return 0;
}

/*
 * Get the cw2217 running state
 * Determine whether the profile needs to be updated 
*/
static int cw2217_get_state(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val;
	int i;
	int reg_profile;

	ret = cw_read(cw_bat->client, REG_MODE_CONFIG, &reg_val);
	if (ret < 0)
		return ret;
	if (reg_val != CONFIG_MODE_ACTIVE)
		return CW2217_NOT_ACTIVE;

	ret = cw_read(cw_bat->client, REG_SOC_ALERT, &reg_val);
	if (ret < 0)
		return ret;
	if (0x00 == (reg_val & CONFIG_UPDATE_FLG))
		return CW2217_PROFILE_NOT_READY;

	for (i = 0; i < SIZE_OF_PROFILE; i++) {
		ret = cw_read(cw_bat->client, (REG_BAT_PROFILE + i), &reg_val);
		if (ret < 0)
			return ret;
		reg_profile = REG_BAT_PROFILE + i;
		CW2217_LOGD("0x%2x = 0x%2x\n", reg_profile, reg_val);
		if(cw_bat->batt_id_ohm < 30000 && cw_bat->batt_id_ohm > 20000)
		{
			if (config_atl_profile_info[i] != reg_val)
				break;
		}
		if(cw_bat->batt_id_ohm < 50000 && cw_bat->batt_id_ohm > 32000)
		{
			if (config_fh_profile_info[i] != reg_val)
				break;
		}
	}
	if ( i != SIZE_OF_PROFILE)
		return CW2217_PROFILE_NEED_UPDATE;

	return 0;
}

/*CW2217 init function, Often called during initialization*/
static int cw_init(struct cw_battery *cw_bat)
{
	int ret;

	CW2217_LOGD("\n");
	ret = cw_get_chip_id(cw_bat);
	if (ret < 0) {
		printk("iic read write error");
		return ret;
	}
	if (cw_bat->chip_id != IC_VCHIP_ID){
		printk("not cw2217B\n");
		return -1;
	}

	ret = cw2217_get_batt_id_ohm(&cw_bat->batt_id_ohm);
	if (ret < 0)
		return ret;

	ret = cw2217_get_state(cw_bat);
	if (ret < 0) {
		printk("iic read write error");
		return ret;
	}

	if (ret != 0) {
		ret = cw_config_start_ic(cw_bat);
		if (ret < 0)
			return ret;
	}
	CW2217_LOGD("cw2217 init success!\n");

	return 0;
}

static void cw_bat_work(struct work_struct *work)
{
	struct delayed_work *delay_work;
	struct cw_battery *cw_bat;
	int ret;

	delay_work = container_of(work, struct delayed_work, work);
	cw_bat = container_of(delay_work, struct cw_battery, battery_delay_work);

	ret = cw_update_data(cw_bat);
	if (ret < 0)
		printk(KERN_ERR "iic read error when update data");

	fg_get_sdm_skin_temp(cw_bat);

	#ifdef CW_PROPERTIES
	#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 1, 0)
	power_supply_changed(&cw_bat->cw_bat); 
	#else
	power_supply_changed(cw_bat->cw_bat); 
	#endif
	#endif

	cw2217_update_batt_readings(cw_bat);

	queue_delayed_work(cw_bat->cwfg_workqueue, &cw_bat->battery_delay_work, msecs_to_jiffies(queue_delayed_work_time));
}

#ifdef CW_PROPERTIES
static int cw_battery_set_property(struct power_supply *psy,
				enum power_supply_property psp,
				const union power_supply_propval *val)
{
	int ret = 0;
#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 1, 0)
	struct cw_battery *cw_bat;
	cw_bat = container_of(psy, struct cw_battery, cw_bat); 
#else
	struct cw_battery *cw_bat;
	cw_bat = static_cw_bat;
#endif

	switch(psp) {
	default:
		ret = -EINVAL; 
		break; 
	}

	return ret;
}


#define CHARGE_FULL 4900000
static int cw_battery_get_property(struct power_supply *psy,
				enum power_supply_property psp,
				union power_supply_propval *val)
{
	int ret = 0;

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 1, 0)
	struct cw_battery *cw_bat;
	cw_bat = container_of(psy, struct cw_battery, cw_bat);
#else
	struct cw_battery *cw_bat = static_cw_bat;
#endif

	switch (psp) {
	case POWER_SUPPLY_PROP_CYCLE_COUNT:
		val->intval = cw_bat->cycle;
		break;
	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = CW_PROPERTIES;
		break;
	case POWER_SUPPLY_PROP_CAPACITY:
		val->intval = cw_bat->batt_ui;
		break;
	case POWER_SUPPLY_PROP_HEALTH:


		if(cw_bat->temp < 0)
			val->intval= POWER_SUPPLY_HEALTH_COLD;
		else if(cw_bat->temp < 150)
			val->intval= POWER_SUPPLY_HEALTH_COOL;
		else if(cw_bat->temp < 450)
			val->intval= POWER_SUPPLY_HEALTH_GOOD;
		else if(cw_bat->temp < 550)
			val->intval= POWER_SUPPLY_HEALTH_WARM;
		else
			val->intval= POWER_SUPPLY_HEALTH_HOT;


		break;
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = cw_bat->voltage <= 0 ? 0 : 1;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = cw_bat->voltage * CW_VOL_UNIT;
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = cw_bat->cw_current;
		break;
	case POWER_SUPPLY_PROP_TECHNOLOGY:
		val->intval = POWER_SUPPLY_TECHNOLOGY_LION;
		break;
	case POWER_SUPPLY_PROP_TEMP:
		val->intval = cw_bat->temp;
		break;

	case POWER_SUPPLY_PROP_CHARGE_FULL:
		val->intval = CHARGE_FULL;
		break;

	default:
		ret = -EINVAL;
		break;
	}

	return ret;
}

static enum power_supply_property cw_battery_properties[] = {
	POWER_SUPPLY_PROP_CYCLE_COUNT,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_TEMP,

	POWER_SUPPLY_PROP_CHARGE_FULL,

};
#endif 

static int cw2217_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
	int ret;
	int loop = 0;
	struct cw_battery *cw_bat;
#ifdef CW_PROPERTIES
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 1, 0)
	struct power_supply_desc *psy_desc;
	struct power_supply_config psy_cfg = {0};
#endif
#endif

	cw_printk("\n");

	cw_bat = devm_kzalloc(&client->dev, sizeof(*cw_bat), GFP_KERNEL);
	if (!cw_bat) {
		printk("%s : cw_bat create fail!\n", __func__);
		return -ENOMEM;
	}

	i2c_set_clientdata(client, cw_bat);
	cw_bat->client = client;


	static_cw_bat = cw_bat;


	mutex_init(&cw_bat->i2c_rw_lock);


	INIT_DELAYED_WORK(&cw_bat->battery_delay_work, cw_bat_work);

	ret = cw_get_chip_id(cw_bat);
	if (ret < 0) {
		printk("iic read write error");
		return ret;
	}
	if (cw_bat->chip_id != IC_VCHIP_ID){
		printk("not cw2217B\n");
		return -1;
	}

	ret = cw2217_parse_dt_adc_channels(cw_bat);
	if(ret < 0)
		return -EPROBE_DEFER;

	ret = cw_init(cw_bat);
	while ((loop++ < CW_RETRY_COUNT) && (ret != 0)) {
		msleep(CW_SLEEP_200MS);
		ret = cw_init(cw_bat);
	}
	if (ret) {
		printk("%s : cw2217 init fail!\n", __func__);
		return ret;
	}

	ret = cw_init_data(cw_bat);
	if (ret) {
		printk("%s : cw2217 init data fail!\n", __func__);
		return ret;
	}

#ifdef CW_PROPERTIES
#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 1, 0)
	cw_bat->cw_bat.name = CW_PROPERTIES;
	cw_bat->cw_bat.type = POWER_SUPPLY_TYPE_BATTERY;
	cw_bat->cw_bat.properties = cw_battery_properties;
	cw_bat->cw_bat.num_properties = ARRAY_SIZE(cw_battery_properties);
	cw_bat->cw_bat.get_property = cw_battery_get_property;
	cw_bat->cw_bat.set_property = cw_battery_set_property;
	ret = power_supply_register(&client->dev, &cw_bat->cw_bat);
	if (ret < 0) {
		power_supply_unregister(&cw_bat->cw_bat);
		return ret;
	}
#else
	psy_desc = devm_kzalloc(&client->dev, sizeof(*psy_desc), GFP_KERNEL);
	if (!psy_desc)
		return -ENOMEM;
	psy_cfg.drv_data = &cw_battery_info_driver;
	psy_desc->name = "coulombmeter";
	psy_desc->type = POWER_SUPPLY_TYPE_BATTERY;
	psy_desc->properties = cw_battery_properties;
	psy_desc->num_properties = ARRAY_SIZE(cw_battery_properties);
	psy_desc->get_property = cw_battery_get_property;
	psy_desc->set_property = cw_battery_set_property;
	cw_bat->cw_bat = power_supply_register(&client->dev, psy_desc, &psy_cfg);
	if (IS_ERR(cw_bat->cw_bat)) {
		ret = PTR_ERR(cw_bat->cw_bat);
		printk(KERN_ERR"failed to register battery: %d\n", ret);
		return ret;
	}
#endif
#endif

	cw_bat->cwfg_workqueue = create_singlethread_workqueue("cwfg_gauge");
	queue_delayed_work(cw_bat->cwfg_workqueue, &cw_bat->battery_delay_work , msecs_to_jiffies(queue_start_work_time));

	cw_printk("cw2217 driver probe success!\n");

	return 0;
}

static int cw2217_remove(struct i2c_client *client)
{
	struct cw_battery *cw_bat = i2c_get_clientdata(client);
	if(IS_ERR(cw_bat)){
		goto err;
	}

	if(!IS_ERR_OR_NULL(cw_bat->battery_delay_work.work.func)){
		cancel_delayed_work_sync(&cw_bat->battery_delay_work);
	}

	if(!IS_ERR_OR_NULL(cw_bat->cwfg_workqueue)){
		destroy_workqueue(cw_bat->cwfg_workqueue);
		cw_bat->cwfg_workqueue = NULL;
	}

	if(!IS_ERR_OR_NULL(cw_bat->cw_bat)){
		power_supply_unregister(cw_bat->cw_bat);
		cw_bat->cw_bat = NULL;
	}

	mutex_destroy(&cw_bat->i2c_rw_lock);
err:
	return 0;
}

#ifdef CONFIG_PM
static int cw_bat_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct cw_battery *cw_bat = i2c_get_clientdata(client);

	if(cw_bat->battery_delay_work.work.func){
		cancel_delayed_work(&cw_bat->battery_delay_work);
	}

	return 0;
}

static int cw_bat_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct cw_battery *cw_bat = i2c_get_clientdata(client);

	if(cw_bat->cwfg_workqueue != NULL){
		queue_delayed_work(cw_bat->cwfg_workqueue, &cw_bat->battery_delay_work, msecs_to_jiffies(20));
	}
	return 0;
}

static const struct dev_pm_ops cw_bat_pm_ops = {
	.suspend  = cw_bat_suspend,
	.resume   = cw_bat_resume,
};
#endif

static const struct i2c_device_id cw2217_id_table[] = {
	{ CWFG_NAME, 0 },
	{ }
};

static struct of_device_id cw2217_match_table[] = {
	{ .compatible = "cellwise,cw2217", },
	{ },
};

static struct i2c_driver cw2217_driver = {
	.driver   = {
		.name = CWFG_NAME,
#ifdef CONFIG_PM
		.pm = &cw_bat_pm_ops,
#endif
		.owner = THIS_MODULE,
		.of_match_table = cw2217_match_table,
	},
	.probe = cw2217_probe,
	.remove = cw2217_remove,
	.id_table = cw2217_id_table,
};

/*
	//Add to dsti file
	cw2217@64 { 
		compatible = "cellwise,cw2217";
		reg = <0x64>;
	} 
*/

module_i2c_driver(cw2217_driver);
MODULE_AUTHOR("Cellwise FAE");
MODULE_DESCRIPTION("CW2217 FGADC Device Driver V1.2");
MODULE_LICENSE("GPL");
