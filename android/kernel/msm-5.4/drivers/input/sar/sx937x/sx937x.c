/*! \file sx937x.c
 * \brief  sx937x Driver
 *
 * Driver for the sx937x
 * Copyright (c) 2011 Semtech Corp
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 2 as
 *  published by the Free Software Foundation.
 */
//#define DEBUG
#define DRIVER_NAME "sx937x"

#define MAX_WRITE_ARRAY_SIZE 32

#include <linux/module.h>
#include <linux/slab.h>
#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/delay.h>
#include <linux/input.h>
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/syscalls.h>
//#include <linux/wakelock.h>
#include <linux/uaccess.h>
#include <linux/sort.h>
#include <linux/gpio.h>
#include <linux/of_gpio.h>
#include <linux/notifier.h>
#include <linux/usb.h>
#include <linux/power_supply.h>
#include <linux/hardware_info.h>
#include "sx937x.h" 	/* main struct, interrupt,init,pointers */

#define SX937x_I2C_M_WR                 0 /* for i2c Write */
#define SX937x_I2C_M_RD                 1 /* for i2c Read */

#define IDLE			    0
#define ACTIVE			  1

#define MAIN_SENSOR		1 //CS1

/* Failer Index */
#define SX937x_ID_ERROR 	1
#define SX937x_NIRQ_ERROR	2
#define SX937x_CONN_ERROR	3
#define SX937x_I2C_ERROR	4

/*! \struct sx937x
 * Specialized struct containing input event data, platform data, and
 * last cap state read if needed.
 */
typedef struct sx937x
{
    pbuttonInformation_t pbuttonInformation;
    psx937x_platform_data_t hw;		/* specific platform data settings */
} sx937x_t, *psx937x_t;

static int irq_gpio_num;

static bool mEnabled = 1;


/*! \fn static int sx937x_i2c_write_16bit(psx93XX_t this, u8 address, u8 value)
 * \brief Sends a write register to the device
 * \param this Pointer to main parent struct
 * \param address 8-bit register address
 * \param value   8-bit register value to write to address
 * \return Value from i2c_master_send
 */



static int sx937x_i2c_write_16bit(psx93XX_t this, u16 reg_addr, u32 buf)
{
    int ret =  -ENOMEM;
    struct i2c_client *i2c = 0;
    struct i2c_msg msg;
    unsigned char w_buf[6];

    if (this && this->bus)
    {
        i2c = this->bus;
        w_buf[0] = (u8)(reg_addr>>8);
        w_buf[1] = (u8)(reg_addr);
        w_buf[2] = (u8)(buf>>24);
        w_buf[3] = (u8)(buf>>16);
        w_buf[4] = (u8)(buf>>8);
        w_buf[5] = (u8)(buf);

        msg.addr = i2c->addr;
        msg.flags = SX937x_I2C_M_WR;
        msg.len = 6; //2bytes regaddr + 4bytes data
        msg.buf = (u8 *)w_buf;

        ret = i2c_transfer(i2c->adapter, &msg, 1);
        if (ret < 0)
            pr_err("[SX937x]: %s - i2c write error %d\n", __func__, ret);

    }
    return ret;
}



/*! \fn static int sx937x_i2c_read_16bit(psx93XX_t this, u8 address, u8 *value)
* \brief Reads a register's value from the device
* \param this Pointer to main parent struct
* \param address 8-Bit address to read from
* \param value Pointer to 8-bit value to save register value to
* \return Value from i2c_smbus_read_byte_data if < 0. else 0
*/
static int sx937x_i2c_read_16bit(psx93XX_t this, u16 reg_addr, u32 *data32)
{
    int ret =  -ENOMEM;
    struct i2c_client *i2c = 0;
    struct i2c_msg msg[2];
    u8 w_buf[2];
    u8 buf[4];

    if (this && this->bus)
    {
        i2c = this->bus;

        w_buf[0] = (u8)(reg_addr>>8);
        w_buf[1] = (u8)(reg_addr);

        msg[0].addr = i2c->addr;
        msg[0].flags = SX937x_I2C_M_WR;
        msg[0].len = 2;
        msg[0].buf = (u8 *)w_buf;

        msg[1].addr = i2c->addr;;
        msg[1].flags = SX937x_I2C_M_RD;
        msg[1].len = 4;
        msg[1].buf = (u8 *)buf;

        ret = i2c_transfer(i2c->adapter, msg, 2);
        if (ret < 0)
            pr_err("[SX937x]: %s - i2c read error %d\n", __func__, ret);

        data32[0] = ((u32)buf[0]<<24) | ((u32)buf[1]<<16) | ((u32)buf[2]<<8) | ((u32)buf[3]);

    }
    return ret;
}


/*! \fn static int read_regStat(psx93XX_t this)
 * \brief Shortcut to read what caused interrupt.
 * \details This is to keep the drivers a unified
 * function that will read whatever register(s)
 * provide information on why the interrupt was caused.
 * \param this Pointer to main parent struct
 * \return If successful, Value of bit(s) that cause interrupt, else 0
 */
static int read_regStat(psx93XX_t this)
{
    u32 data = 0;
    if (this)
    {
        if (sx937x_i2c_read_16bit(this,SX937X_IRQ_SOURCE,&data) > 0)
            return (data & 0x00FF);
    }
    return 0;
}

static int sx937x_Hardware_Check(psx93XX_t this)
{
    int ret;
    u32 failcode;
    u8 loop = 0;
    this->failStatusCode = 0;

    //Check th IRQ Status
    while(this->get_nirq_low && this->get_nirq_low())
    {
        read_regStat(this);
        msleep(100);
        if(++loop >10)
        {
            this->failStatusCode = SX937x_NIRQ_ERROR;
            break;
        }
    }

    //Check I2C Connection
    ret = sx937x_i2c_read_16bit(this, SX937X_DEVICE_INFO, &failcode);
    if(ret < 0)
    {
        this->failStatusCode = SX937x_I2C_ERROR;
    }

    dev_info(this->pdev, "[SX937x]: sx937x failcode = 0x%x\n",this->failStatusCode);

#ifdef HQ_NON_GKI
    if(this->failStatusCode == 0)
    {
        get_hardware_info_data(HWID_SAR_SENSOR_1, "sx937x");
    }
#endif

    return (int)this->failStatusCode;
}

static int sx937x_global_variable_init(psx93XX_t this)
{
    this->irq_disabled = 0;
    this->failStatusCode = 0;
    this->reg_in_dts = true;
    return 0;
}

/*! \brief Perform a manual offset calibration
* \param this Pointer to main parent struct
* \return Value return value from the write register
 */
static int manual_offset_calibration(psx93XX_t this)
{
    int ret = 0;
    dev_info(this->pdev,"%s", __func__);
    ret = sx937x_i2c_write_16bit(this, SX937X_COMMAND, SX937x_COMPENSATION_CONTROL);
    return ret;

}

/****************************************************************************/
/*! \brief sysfs show function for manual calibration which currently just
 * returns register value.
 */
static ssize_t manual_offset_calibration_show(struct device *dev,
        struct device_attribute *attr, char *buf)
{
    u32 reg_value = 0;
    psx93XX_t this = dev_get_drvdata(dev);

    dev_err(this->pdev, "[SX937x]: Reading IRQSTAT_REG\n");
    sx937x_i2c_read_16bit(this,SX937X_IRQ_SOURCE,&reg_value);
    return sprintf(buf, "%d\n", reg_value);
}


static ssize_t manual_offset_calibration_store(struct device *dev,
        struct device_attribute *attr, const char *buf, size_t count)
{
    unsigned long val;
    psx93XX_t this = dev_get_drvdata(dev);

    if (kstrtoul(buf, 10, &val))                //(strict_strtoul(buf, 10, &val)) {
    {
        pr_err("[SX937x]: %s - Invalid Argument\n", __func__);
        return -EINVAL;
    }

    if (val)
        manual_offset_calibration(this);

    return count;
}



#ifdef HQ_NON_GKI
psx93XX_t sx937x_sar_usb;
extern int register_sar_notifier(struct notifier_block *nb);
static int sar_charger_notifier_callback(struct notifier_block *nb,
                                unsigned long val, void *v) 
{
    queue_work(sx937x_sar_usb->charger_notify_wq, &sx937x_sar_usb->update_charger);
    return 0;
}

static void sar_update_charger(struct work_struct *work)
{
    int ret = 0;
    dev_err(sx937x_sar_usb->pdev, "%s", __func__);
    mutex_lock(&sx937x_sar_usb->usb_mutex);
    ret = manual_offset_calibration(sx937x_sar_usb);
    mutex_unlock(&sx937x_sar_usb->usb_mutex);
}

void sar_plat_charger_init(void)
{
    int ret = 0;

    sx937x_sar_usb->charger_notify_wq = create_singlethread_workqueue("sar_charger_wq");

    if (!sx937x_sar_usb->charger_notify_wq) {
        dev_info( sx937x_sar_usb->pdev, "allocate sar_charger_notify_wq failed\n");
        return;
    }

    INIT_WORK(&sx937x_sar_usb->update_charger, sar_update_charger);
    mutex_init(&sx937x_sar_usb->usb_mutex);
    sx937x_sar_usb->notifier_charger.notifier_call = sar_charger_notifier_callback;
    ret = register_sar_notifier(&sx937x_sar_usb->notifier_charger);

    if (ret < 0)
        dev_info( sx937x_sar_usb->pdev, "power_supply_reg_notifier failed\n");
}
#endif


static ssize_t sx937x_register_write_store(struct device *dev,
        struct device_attribute *attr, const char *buf, size_t count)
{
    u32 reg_address = 0, val = 0;
    psx93XX_t this = dev_get_drvdata(dev);

    if (sscanf(buf, "%x,%x", &reg_address, &val) != 2)
    {
        pr_err("[SX937x]: %s - The number of data are wrong\n",__func__);
        return -EINVAL;
    }
    pr_info("[SX937x]: %s - The %x of data are %x\n",__func__, reg_address, val);

    sx937x_i2c_write_16bit(this, reg_address, val);

    return count;
}

//read registers not include the advanced one
static unsigned int register_read_store_val;//for apk tools
static ssize_t sx933x_register_read_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{

	return sprintf(buf, "0x%x \n", register_read_store_val); //for apk tools
}

static ssize_t sx937x_register_read_store(struct device *dev,
        struct device_attribute *attr, const char *buf, size_t count)
{
    u32 val=0;
    int regist = 0;
    psx93XX_t this = dev_get_drvdata(dev);

    dev_info(this->pdev, "Reading register\n");

    if (sscanf(buf, "%x", &regist) != 1)
    {
        pr_err("[SX937x]: %s - The number of data are wrong\n",__func__);
        return -EINVAL;
    }

    sx937x_i2c_read_16bit(this, regist, &val);
    register_read_store_val = val; //for apk tools
    //pr_info("%s reg 0x%X= 0x%X\n", __func__, regist, val);

    return count;
}

struct raw_data_t{
	s32 useful;
	s32 average;
	s32 diff;
	u16 offset;
};
struct raw_data_t raw_data_phase[8];

static ssize_t sx937x_raw_data_show(struct device *dev, struct device_attribute *attr, char *buf) //for apk tools
{
	char *p = buf;
	u8 csx, index;
	s32 useful, average, diff;
	u32 uData;
	u16 offset;
	psx93XX_t this = dev_get_drvdata(dev);
	if(this) {
		for(csx =0; csx<8; csx++)
		{
			index = csx*4;
			sx937x_i2c_read_16bit(this, SX937X_USEFUL_PH0 + index, &uData);
			useful = (s32)uData>>10;
			sx937x_i2c_read_16bit(this, SX937X_AVERAGE_PH0 + index, &uData);
			average = (s32)uData>>10;
			sx937x_i2c_read_16bit(this, SX937X_DIFF_PH0 + index, &uData);
			diff = (s32)uData>>10;
			sx937x_i2c_read_16bit(this, SX937X_OFFSET_PH0 + index*3, &uData);
			offset = (u16)(uData & 0x3FFF);

			raw_data_phase[csx].useful = useful;
			raw_data_phase[csx].average = average;
			raw_data_phase[csx].diff = diff;
			raw_data_phase[csx].offset = offset;
		}
		//for apk tools
		p += snprintf(p,PAGE_SIZE, "0,%d,%d,%d,%d,1,%d,%d,%d,%d,2,%d,%d,%d,%d,3,%d,%d,%d,%d,4,%d,%d,%d,%d,5,%d,%d,%d,%d,6,%d,%d,%d,%d,7,%d,%d,%d,%d,8 \n",
                        //"1,%d,%d,%d,%d,"
                        //"2,%d,%d,%d,%d,"
                        //"3,%d,%d,%d,%d \n",
                        raw_data_phase[0].useful,
                        raw_data_phase[0].average,
                        raw_data_phase[0].diff,
                        raw_data_phase[0].offset,

                       	raw_data_phase[1].useful,
                        raw_data_phase[1].average,
                        raw_data_phase[1].diff,
                        raw_data_phase[1].offset,

                        raw_data_phase[2].useful,
                        raw_data_phase[2].average,
                        raw_data_phase[2].diff,
                        raw_data_phase[2].offset,

                        raw_data_phase[3].useful,
                        raw_data_phase[3].average,
                        raw_data_phase[3].diff,
                        raw_data_phase[3].offset,
						
				   		raw_data_phase[4].useful,
					   	raw_data_phase[4].average,
					   	raw_data_phase[4].diff,
					   	raw_data_phase[4].offset,
						
				   		raw_data_phase[5].useful,
					   	raw_data_phase[5].average,
					   	raw_data_phase[5].diff,
					   	raw_data_phase[5].offset,

					   	raw_data_phase[6].useful,
					   	raw_data_phase[6].average,
					   	raw_data_phase[6].diff,
					   	raw_data_phase[6].offset,

					   	raw_data_phase[7].useful,
					   	raw_data_phase[7].average,
					   	raw_data_phase[7].diff,
					   	raw_data_phase[7].offset);

	}
	return (p-buf);
}

static ssize_t sx937x_regproxstatus_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	char *p = buf;
	u32 read_val; 
	psx93XX_t this = dev_get_drvdata(dev);

	if(this) {
		sx937x_i2c_read_16bit(this, SX937X_DEVICE_STATUS_A, &read_val);
		p += sprintf(p, "0x%x,0, \n", read_val);	//for apk tools
	}
	return (p-buf);
}


static ssize_t sx937x_enable_store(struct device *dev,
        struct device_attribute *attr, const char *buf, size_t count)
{
    u32 phases=0;
	u32 val;
    psx93XX_t this = dev_get_drvdata(dev);

    if (sscanf(buf, "%x", &phases) != 1)
    {
        pr_err("[SX937x]: %s - The number of data are wrong\n",__func__);
        return -EINVAL;
    }
	pr_info("%s enable phases= 0x%X\n", __func__, phases);	
	phases &= 0xFF;
	
    sx937x_i2c_read_16bit(this, SX937X_GENERAL_SETUP, &val);
	val &= ~0xFF;
	val |= phases;
	
    pr_info("%s set reg 0x8020= 0x%X\n",__func__, val);
	sx937x_i2c_write_16bit(this, SX937X_GENERAL_SETUP, val);
	sx937x_i2c_write_16bit(this, SX937X_COMMAND, SX937x_PHASE_CONTROL);

    return count;
}

static void read_dbg_raw(psx93XX_t this)
{
	int ph, state;
	u32 uData, ph_sel;
	s32 ant_use, ant_raw;
	s32 avg, diff;
	u16 off;
	s32 adc_min, adc_max, use_flt_dlt_var;
	s32 ref_a_use=0, ref_b_use=0,ref_c_use=0;
	int ref_ph_a,ref_ph_b;
	int ref_ph_c = -1;

	psx937x_t pDevice = NULL;
	psx937x_platform_data_t pdata = NULL;

	pDevice = this->pDevice;
	pdata = pDevice->hw;
	ref_ph_a = pdata->ref_phase_a;
	ref_ph_b = pdata->ref_phase_b;
	dev_info(this->pdev, "[SX937x] ref_ph_a= %d ref_ph_b= %d\n", ref_ph_a, ref_ph_b);

	sx937x_i2c_read_16bit(this, SX937X_DEVICE_STATUS_A, &uData);
	dev_info(this->pdev, "SX937X_DEVICE_STATUS_A= 0x%X\n", uData);

	if(ref_ph_a != -1)
	{
		sx937x_i2c_read_16bit(this, SX937X_USEFUL_PH0 + ref_ph_a*4, &uData);
		ref_a_use = (s32)uData >> 10;
	}
	if(ref_ph_b != -1)
	{
		sx937x_i2c_read_16bit(this, SX937X_USEFUL_PH0 + ref_ph_b*4, &uData);
		ref_b_use = (s32)uData >> 10;
	}
	if(ref_ph_c != -1)
	{
		sx937x_i2c_read_16bit(this, SX937X_USEFUL_PH0 + ref_ph_c*4, &uData);
		ref_c_use = (s32)uData >> 10;
	}

	sx937x_i2c_read_16bit(this, SX937X_DEBUG_SETUP, &ph_sel);

	sx937x_i2c_read_16bit(this, SX937X_DEBUG_READBACK_0, &uData);
	adc_min = (s32)uData>>10;
	sx937x_i2c_read_16bit(this, SX937X_DEBUG_READBACK_1, &uData);
	adc_max = (s32)uData>>10;
	sx937x_i2c_read_16bit(this, SX937X_DEBUG_READBACK_2, &uData);
	ant_raw = (s32)uData>>10;
	sx937x_i2c_read_16bit(this, SX937X_DEBUG_READBACK_3, &uData);
	use_flt_dlt_var = (s32)uData>>4;

	ph = (ph_sel >>= 3) & 0x7;
	if (ph >=0 && ph <= 7)
	{
		sx937x_i2c_read_16bit(this, SX937X_USEFUL_PH0 + ph*4, &uData);
		ant_use = (s32)uData>>10;

		sx937x_i2c_read_16bit(this, SX937X_AVERAGE_PH0 + ph*4, &uData);
		avg = (s32)uData>>10;
		sx937x_i2c_read_16bit(this, SX937X_DIFF_PH0 + ph*4, &uData);
		diff = (s32)uData>>10;
		sx937x_i2c_read_16bit(this, SX937X_OFFSET_PH0 + ph*4*3, &uData);
		off = (u16)(uData & 0x7FFF);
		state = psmtcButtons[ph].state;
		/*
		dev_info(this->pdev,
		"SMTC_DBG PH= %d USE= %d RAW= %d PH%d_USE= %d PH%d_USE= %d PH%d_USE= %d STATE= %d AVG= %d DIFF= %d OFF= %d ADC_MIN= %d ADC_MAX= %d DLT= %d SMTC_END\n",
		ph,    ant_use, ant_raw, ref_ph_a, ref_a_use,  ref_ph_b, ref_b_use, ref_ph_c, ref_c_use, state, avg, diff, off, adc_min, adc_max,use_flt_dlt_var);		
		*/
	}
	else
	{
		dev_info(this->pdev, "read_dbg_raw(): invalid reg_val= 0x%X\n", ph_sel);
	}
}

static void read_rawData(psx93XX_t this)
{
	u8 csx, index;
	s32 useful, average, diff;
	s32 ref_a_use=0, ref_b_use=0, ref_c_use=0;
	u32 uData;
	u16 offset;
	int state;
	psx937x_t pDevice = NULL;
	psx937x_platform_data_t pdata = NULL;
	int ref_ph_a, ref_ph_b, ref_ph_c;

	if(this)
	{
		pDevice = this->pDevice;
    	pdata = pDevice->hw;
		ref_ph_a = pdata->ref_phase_a;
		ref_ph_b = pdata->ref_phase_b;
		ref_ph_c = pdata->ref_phase_c;
		dev_info(this->pdev, "[SX937x] ref_ph_a= %d ref_ph_b= %d ref_ph_c= %d\n", ref_ph_a, ref_ph_b, ref_ph_c);

		sx937x_i2c_read_16bit(this, SX937X_DEVICE_STATUS_A, &uData);
		dev_info(this->pdev, "SX937X_DEVICE_STATUS_A= 0x%X\n", uData);

		if(ref_ph_a != -1)
		{
			sx937x_i2c_read_16bit(this, SX937X_USEFUL_PH0 + ref_ph_a*4, &uData);
			ref_a_use = (s32)uData >> 10;
		}
		if(ref_ph_b != -1)
		{
			sx937x_i2c_read_16bit(this, SX937X_USEFUL_PH0 + ref_ph_b*4, &uData);
			ref_b_use = (s32)uData >> 10;
		}
		if(ref_ph_c != -1)
		{
			sx937x_i2c_read_16bit(this, SX937X_USEFUL_PH0 + ref_ph_c*4, &uData);
			ref_c_use = (s32)uData >> 10;
		}	

		for(csx =0; csx<8; csx++)
		{
			index = csx*4;
			sx937x_i2c_read_16bit(this, SX937X_USEFUL_PH0 + index, &uData);
			useful = (s32)uData>>10;
			sx937x_i2c_read_16bit(this, SX937X_AVERAGE_PH0 + index, &uData);
			average = (s32)uData>>10;
			sx937x_i2c_read_16bit(this, SX937X_DIFF_PH0 + index, &uData);
			diff = (s32)uData>>10;
			sx937x_i2c_read_16bit(this, SX937X_OFFSET_PH0 + index*3, &uData);
			offset = (u16)(uData & 0x3FFF);

			state = psmtcButtons[csx].state;
			/*
			dev_info(this->pdev,
			"SMTC_DAT PH= %d DIFF= %d USE= %d PH%d_USE= %d PH%d_USE= %d PH%d_USE= %d STATE= %d OFF= %d AVG= %d SMTC_END\n",
			csx, diff, useful, ref_ph_a, ref_a_use, ref_ph_b, ref_b_use, ref_ph_c, ref_c_use, state, offset, average);		
			*/
		}
		read_dbg_raw(this);
	}
}
/*static ssize_t sx937x_raw_data_show(struct device *dev,
                                    struct device_attribute *attr, char *buf)
{
    psx93XX_t this = dev_get_drvdata(dev);
    read_rawData(this);
    return 0;
}*/
static DEVICE_ATTR(manual_calibrate, 0664, manual_offset_calibration_show,manual_offset_calibration_store);
static DEVICE_ATTR(register_write,  0664, NULL,sx937x_register_write_store);
static DEVICE_ATTR(register_read,0664, sx933x_register_read_show,sx937x_register_read_store);
static DEVICE_ATTR(raw_data,0664,sx937x_raw_data_show,NULL);
static DEVICE_ATTR(regproxstatus,0664,sx937x_regproxstatus_show,NULL);
static DEVICE_ATTR(enable, 0664, NULL,sx937x_enable_store);

static struct attribute *sx937x_attributes[] =
{
    &dev_attr_manual_calibrate.attr,
    &dev_attr_register_write.attr,
    &dev_attr_register_read.attr,
    &dev_attr_raw_data.attr,
    &dev_attr_regproxstatus.attr,
    &dev_attr_enable.attr,
    NULL,
};
static struct attribute_group sx937x_attr_group =
{
    .attrs = sx937x_attributes,
};

/**************************************/

/*! \brief  Initialize I2C config from platform data
 * \param this Pointer to main parent struct
 */
static void sx937x_reg_init(psx93XX_t this)
{
    psx937x_t pDevice = 0;
    psx937x_platform_data_t pdata = 0;
    int i = 0;
    //uint32_t tmpvalue;
    /* configure device */
    dev_info(this->pdev, "[SX937x]:Going to Setup I2C Registers\n");
    if (this && (pDevice = this->pDevice) && (pdata = pDevice->hw))
    {

        if (this->reg_in_dts == true)
        {
			i = 0;
            while ( i < pdata->i2c_reg_num)
            {
                /* Write all registers/values contained in i2c_reg */

                dev_info(this->pdev, "[SX937x]: Going to Write Reg from dts: 0x%x Value: 0x%x\n",
                         pdata->pi2c_reg[i].reg,pdata->pi2c_reg[i].val);

                sx937x_i2c_write_16bit(this, pdata->pi2c_reg[i].reg,pdata->pi2c_reg[i].val);
                i++;
            }
        }
        else     // use static ones!!
        {
            while ( i < ARRAY_SIZE(sx937x_i2c_reg_setup))
            {
                /* Write all registers/values contained in i2c_reg */

                dev_info(this->pdev, "[SX937x]:Going to Write Reg: 0x%x Value: 0x%x\n",
                         sx937x_i2c_reg_setup[i].reg,sx937x_i2c_reg_setup[i].val);

                sx937x_i2c_write_16bit(this, sx937x_i2c_reg_setup[i].reg,sx937x_i2c_reg_setup[i].val);
                i++;
            }
        }
        /*******************************************************************************/
        sx937x_i2c_write_16bit(this, SX937X_COMMAND,SX937x_PHASE_CONTROL);  //enable phase control
    }
    else
    {
        dev_err(this->pdev, "[SX937x]: ERROR! platform data 0x%p\n",pDevice->hw);
    }

}


/*! \fn static int initialize(psx93XX_t this)
 * \brief Performs all initialization needed to configure the device
 * \param this Pointer to main parent struct
 * \return Last used command's return value (negative if error)
 */
static int initialize(psx93XX_t this)
{
    int ret;
    if (this)
    {
        pr_info("[SX937x]: SX937x income initialize\n");
        /* prepare reset by disabling any irq handling */
        this->irq_disabled = 1;
        disable_irq(this->irq);
        /* perform a reset */
        sx937x_i2c_write_16bit(this, SX937X_DEVICE_RESET, SX937x_I2C_SOFTRESET_VALUE);
        /* wait until the reset has finished by monitoring NIRQ */
        dev_info(this->pdev, "Sent Software Reset. Waiting until device is back from reset to continue.\n");
        /* just sleep for awhile instead of using a loop with reading irq status */
        msleep(100);
        ret = sx937x_global_variable_init(this);
        sx937x_reg_init(this);
        msleep(100); /* make sure everything is running */
        manual_offset_calibration(this);

        /* re-enable interrupt handling */
        enable_irq(this->irq);

        enable_irq_wake(this->irq);

        /* make sure no interrupts are pending since enabling irq will only
        * work on next falling edge */
        read_regStat(this);
        return 0;
    }
    return -ENOMEM;
}

/*!
 * \brief Handle what to do when a touch occurs
 * \param this Pointer to main parent struct
 */
static void touchProcess(psx93XX_t this)
{
    int counter = 0;
    u32 i = 0;
    int numberOfButtons = 0;
    psx937x_t pDevice = NULL;
    struct _buttonInfo *buttons = NULL;
    struct input_dev *input = NULL;

    struct _buttonInfo *pCurrentButton  = NULL;

    if (this && (pDevice = this->pDevice))
    {
        sx937x_i2c_read_16bit(this, SX937X_DEVICE_STATUS_A, &i);

        buttons = pDevice->pbuttonInformation->buttons;
        input = pDevice->pbuttonInformation->input;
        numberOfButtons = pDevice->pbuttonInformation->buttonSize;

        if (unlikely( (buttons==NULL) || (input==NULL) ))
        {
            dev_err(this->pdev, "[SX937x]:ERROR!! buttons or input NULL!!!\n");
            return;
        }

        for (counter = 0; counter < numberOfButtons; counter++)
        {
            pCurrentButton = &buttons[counter];
            if (pCurrentButton==NULL)
            {
                dev_err(this->pdev,"[SX937x]:ERROR!! current button at index: %d NULL!!!\n", counter);
                return; // ERRORR!!!!
            }
            switch (pCurrentButton->state)
            {
            case IDLE: /* Button is not being touched! */
                if (((i & pCurrentButton->mask) == pCurrentButton->mask))
                {
                    /* User pressed button */
                    dev_info(this->pdev, "[SX937x]:Button %d touched\n", counter);
                    input_report_key(input, pCurrentButton->keycode, 1);
                    pCurrentButton->state = ACTIVE;
                }
                else
                {
                    dev_info(this->pdev, "[SX937x]:Button %d already released.\n",counter);
                }
                break;
            case ACTIVE: /* Button is being touched! */
                if (((i & pCurrentButton->mask) != pCurrentButton->mask))
                {
                    /* User released button */
                    dev_info(this->pdev, "[SX937x]:Button %d released\n",counter);
                    input_report_key(input, pCurrentButton->keycode, 0);
                    pCurrentButton->state = IDLE;
                }
                else
                {
                    dev_info(this->pdev, "[SX937x]:Button %d still touched.\n",counter);
                }
                break;
            default: /* Shouldn't be here, device only allowed ACTIVE or IDLE */
                break;
            };
        }
        input_sync(input);

        dev_info(this->pdev, "Leaving touchProcess()\n");
    }
}

static int sx937x_parse_dt(struct sx937x_platform_data *pdata, struct device *dev)
{
    struct device_node *dNode = dev->of_node;
    enum of_gpio_flags flags;
	//u8 ref_phases;
    //int ret;

    if (dNode == NULL)
        return -ENODEV;

    pdata->irq_gpio= of_get_named_gpio_flags(dNode,
                     "Semtech,nirq-gpio", 0, &flags);
    irq_gpio_num = pdata->irq_gpio;
    if (pdata->irq_gpio < 0)
    {
        pr_err("[SX937x]: %s - get irq_gpio error\n", __func__);
        return -ENODEV;
    }

	pdata->ref_phase_a = -1;
	pdata->ref_phase_b = -1;
	pdata->ref_phase_c = -1;
	if ( of_property_read_u32(dNode,"Semtech,ref-phases-a",&pdata->ref_phase_a) )
	{
		pr_err("[SX937x]: %s - get ref-phases error\n", __func__);
        return -ENODEV;
	}
	if ( of_property_read_u32(dNode,"Semtech,ref-phases-b",&pdata->ref_phase_b) )
	{
		pr_err("[SX937x]: %s - get ref-phases-b error\n", __func__);
        return -ENODEV;
	}
	if ( of_property_read_u32(dNode,"Semtech,ref-phases-c",&pdata->ref_phase_c) )
	{
		pr_err("[SX937x]: %s - get ref-phases-b error\n", __func__);
        return -ENODEV;
	}
	pr_info("[SX937x]: %s ref_phase_a= %d ref_phase_b= %d ref_phase_c= %d\n", 
		__func__, pdata->ref_phase_a, pdata->ref_phase_b, pdata->ref_phase_c);

    /***********************************************************************/
    // load in registers from device tree
    of_property_read_u32(dNode,"Semtech,reg-num",&pdata->i2c_reg_num);
    // layout is register, value, register, value....
    // if an extra item is after just ignore it. reading the array in will cause it to fail anyway
    pr_info("[sx937x]:%s -  size of elements %d \n", __func__,pdata->i2c_reg_num);
    if (pdata->i2c_reg_num > 0)
    {
        // initialize platform reg data array
        pdata->pi2c_reg = devm_kzalloc(dev,sizeof(struct smtc_reg_data)*pdata->i2c_reg_num, GFP_KERNEL);
        if (unlikely(pdata->pi2c_reg == NULL))
        {
            return -ENOMEM;
        }

        // initialize the array
        if (of_property_read_u32_array(dNode,"Semtech,reg-init",(u32*)&(pdata->pi2c_reg[0]),sizeof(struct smtc_reg_data)*pdata->i2c_reg_num/sizeof(u32)))
            return -ENOMEM;
    }
    /***********************************************************************/

    pr_info("[SX937x]: %s -[%d] parse_dt complete\n", __func__,pdata->irq_gpio);
    return 0;
}

/* get the NIRQ state (1->NIRQ-low, 0->NIRQ-high) */
static int sx937x_init_platform_hw(struct i2c_client *client)
{
    psx93XX_t this = i2c_get_clientdata(client);
    struct sx937x *pDevice = NULL;
    struct sx937x_platform_data *pdata = NULL;

    int rc = -1;

    pr_info("[SX937x] : %s init_platform_hw start!",__func__);

    if (this && (pDevice = this->pDevice) && (pdata = pDevice->hw))
    {
        if (gpio_is_valid(pdata->irq_gpio))
        {
            rc = gpio_request(pdata->irq_gpio, "sx937x_irq_gpio");
            if (rc < 0)
            {
                dev_err(this->pdev, "SX937x Request gpio. Fail![%d]\n", rc);
                return rc;
            }
            rc = gpio_direction_input(pdata->irq_gpio);
            if (rc < 0)
            {
                dev_err(this->pdev, "SX937x Set gpio direction. Fail![%d]\n", rc);
                return rc;
            }
            this->irq = client->irq = gpio_to_irq(pdata->irq_gpio);
        }
        else
        {
            dev_err(this->pdev, "SX937x Invalid irq gpio num.(init)\n");
        }
    }
    else
    {
        pr_err("[SX937x] : %s - Do not init platform HW", __func__);
    }

    pr_err("[SX937x]: %s - sx937x_irq_debug\n",__func__);
    return rc;
}

static void sx937x_exit_platform_hw(struct i2c_client *client)
{
    psx93XX_t this = i2c_get_clientdata(client);
    struct sx937x *pDevice = NULL;
    struct sx937x_platform_data *pdata = NULL;

    if (this && (pDevice = this->pDevice) && (pdata = pDevice->hw))
    {
        if (gpio_is_valid(pdata->irq_gpio))
        {
            gpio_free(pdata->irq_gpio);
        }
        else
        {
            dev_err(this->pdev, "Invalid irq gpio num.(exit)\n");
        }
    }
    return;
}

static int sx937x_get_nirq_state(void)
{
    return  !gpio_get_value(irq_gpio_num);
}

/*! \fn static int sx937x_probe(struct i2c_client *client, const struct i2c_device_id *id)
 * \brief Probe function
 * \param client pointer to i2c_client
 * \param id pointer to i2c_device_id
 * \return Whether probe was successful
 */
static int sx937x_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
    int i = 0;
    int err = 0;

    psx93XX_t this = 0;
    psx937x_t pDevice = 0;
    psx937x_platform_data_t pplatData = 0;
    struct totalButtonInformation *pButtonInformationData = NULL;
    struct input_dev *input = NULL;
    struct i2c_adapter *adapter = to_i2c_adapter(client->dev.parent);

    if (!i2c_check_functionality(adapter, I2C_FUNC_SMBUS_READ_WORD_DATA))
    {
        dev_err(&client->dev, "[SX937x]:Check i2c functionality.Fail!\n");
        err = -EIO;
        return err;
    }

    this = devm_kzalloc(&client->dev,sizeof(sx93XX_t), GFP_KERNEL); /* create memory for main struct */
    if(!this)    
    {
        dev_err(&client->dev, "[SX937x]:devm_kzalloc failed\n");
        err = -ENOMEM;
        return err;
    }
    pButtonInformationData = devm_kzalloc(&client->dev , sizeof(struct totalButtonInformation), GFP_KERNEL);
    if (!pButtonInformationData)
    {
        dev_err(&client->dev, "[SX937x]:Failed to allocate memory(totalButtonInformation)\n");
        err = -ENOMEM;
        return err;
    }

    pButtonInformationData->buttonSize = ARRAY_SIZE(psmtcButtons);
    pButtonInformationData->buttons =  psmtcButtons;
    pplatData = devm_kzalloc(&client->dev,sizeof(struct sx937x_platform_data), GFP_KERNEL);
    if (!pplatData)
    {
        dev_err(&client->dev, "[SX937x]:platform data is required!\n");
        return -EINVAL;
    }
    pplatData->get_is_nirq_low = sx937x_get_nirq_state;
    pplatData->pbuttonInformation = pButtonInformationData;

    client->dev.platform_data = pplatData;
    err = sx937x_parse_dt(pplatData, &client->dev);
    if (err)
    {
        dev_err(&client->dev, "[SX937x]:could not setup pin\n");
        return ENODEV;
    }

    pplatData->init_platform_hw = sx937x_init_platform_hw;
    dev_err(&client->dev, "[SX937x]:SX937x init_platform_hw done!\n");

    if (this)
    {
        dev_info(&client->dev, "[SX937x]:SX937x initialize start!!");
        /* In case we need to reinitialize data
        * (e.q. if suspend reset device) */
        this->init = initialize;
        /* shortcut to read status of interrupt */
        this->refreshStatus = read_regStat;
        /* pointer to function from platform data to get pendown
        * (1->NIRQ=0, 0->NIRQ=1) */
        this->get_nirq_low = pplatData->get_is_nirq_low;
        /* save irq in case we need to reference it */
        this->irq = client->irq;
        /* do we need to create an irq timer after interrupt ? */
        this->useIrqTimer = 0;

        /* Setup function to call on corresponding reg irq source bit */
        if (MAX_NUM_STATUS_BITS>= 8)
        {
            this->statusFunc[0] = 0; /* TXEN_STAT */
            this->statusFunc[1] = 0; /* UNUSED */
            this->statusFunc[2] = 0; /* UNUSED */
            this->statusFunc[3] = read_rawData; /* CONV_STAT */
            this->statusFunc[4] = touchProcess; /* COMP_STAT */
            this->statusFunc[5] = touchProcess; /* RELEASE_STAT */
            this->statusFunc[6] = touchProcess; /* TOUCH_STAT  */
	    this->statusFunc[7] = 0; /* RESET_STAT */
        }

        /* setup i2c communication */
        this->bus = client;
        i2c_set_clientdata(client, this);

        /* record device struct */
        this->pdev = &client->dev;

        /* create memory for device specific struct */
        this->pDevice = pDevice = devm_kzalloc(&client->dev,sizeof(sx937x_t), GFP_KERNEL);
        dev_info(&client->dev, "[SX937x]:\t Initialized Device Specific Memory: 0x%p\n",pDevice);


#ifdef HQ_NON_GKI
        sx937x_sar_usb = this;
        sar_plat_charger_init();
#endif

        if (pDevice)
        {
            /* for accessing items in user data (e.g. calibrate) */
            err = sysfs_create_group(&client->dev.kobj, &sx937x_attr_group);
            //sysfs_create_group(client, &sx937x_attr_group);

            /* Add Pointer to main platform data struct */
            pDevice->hw = pplatData;

            /* Check if we hava a platform initialization function to call*/
            if (pplatData->init_platform_hw)
                pplatData->init_platform_hw(client);

            /* Initialize the button information initialized with keycodes */
            pDevice->pbuttonInformation = pplatData->pbuttonInformation;
            /* Create the input device */
            input = input_allocate_device();
            if (!input)
            {
                return -ENOMEM;
            }
            /* Set all the keycodes */
            __set_bit(EV_KEY, input->evbit);
#if 1
            for (i = 0; i < pButtonInformationData->buttonSize; i++)
            {
                __set_bit(pButtonInformationData->buttons[i].keycode,input->keybit);
                pButtonInformationData->buttons[i].state = IDLE;
            }
#endif
            /* save the input pointer and finish initialization */
            pButtonInformationData->input = input;
            input->name = "SX937x Cap Touch";
            input->id.bustype = BUS_I2C;
            if(input_register_device(input))
            {
                return -ENOMEM;
            }
        }

        sx93XX_IRQ_init(this);
        /* call init function pointer (this should initialize all registers */
        if (this->init)
        {
            this->init(this);
        }
        else
        {
            dev_err(this->pdev,"[SX937x]:No init function!!!!\n");
            return -ENOMEM;
        }
    }
    else
    {
        return -1;
    }

    sx937x_Hardware_Check(this);
    pplatData->exit_platform_hw = sx937x_exit_platform_hw;

    dev_info(&client->dev, "[SX937x]:sx937x_probe() Done\n");

    return 0;
}

/*! \fn static int sx937x_remove(struct i2c_client *client)
 * \brief Called when device is to be removed
 * \param client Pointer to i2c_client struct
 * \return Value from sx93XX_remove()
 */
//static int __devexit sx937x_remove(struct i2c_client *client)
static int sx937x_remove(struct i2c_client *client)
{
    psx937x_platform_data_t pplatData =0;
    psx937x_t pDevice = 0;
    psx93XX_t this = i2c_get_clientdata(client);
    if (this && (pDevice = this->pDevice))
    {
        input_unregister_device(pDevice->pbuttonInformation->input);

        sysfs_remove_group(&client->dev.kobj, &sx937x_attr_group);
        pplatData = client->dev.platform_data;
        if (pplatData && pplatData->exit_platform_hw)
            pplatData->exit_platform_hw(client);
        kfree(this->pDevice);
    }
    return sx93XX_remove(this);
}
#if 1//def CONFIG_PM
/*====================================================*/
/***** Kernel Suspend *****/
static int sx937x_suspend(struct device *dev)
{
    psx93XX_t this = dev_get_drvdata(dev);

    mEnabled = 0;

    sx93XX_suspend(this);
    return 0;
}
/***** Kernel Resume *****/
static int sx937x_resume(struct device *dev)
{
    psx93XX_t this = dev_get_drvdata(dev);

    mEnabled = 1;

    sx93XX_resume(this);
    return 0;
}
/*====================================================*/
#else
#define sx937x_suspend		NULL
#define sx937x_resume		NULL
#endif /* CONFIG_PM */

static struct i2c_device_id sx937x_idtable[] =
{
    { DRIVER_NAME, 0 },
    { }
};
MODULE_DEVICE_TABLE(i2c, sx937x_idtable);
#ifdef CONFIG_OF
static struct of_device_id sx937x_match_table[] =
{
    { .compatible = "Semtech,sx937x",},
    { },
};
#else
#define sx937x_match_table NULL
#endif
static const struct dev_pm_ops sx937x_pm_ops =
{
    .suspend = sx937x_suspend,
    .resume = sx937x_resume,
};
static struct i2c_driver sx937x_driver =
{
    .driver = {
        .owner			= THIS_MODULE,
        .name			= DRIVER_NAME,
        .of_match_table	= sx937x_match_table,
        .pm				= &sx937x_pm_ops,
    },
    .id_table		= sx937x_idtable,
          .probe			= sx937x_probe,
                  .remove			= sx937x_remove,
                     };
static int __init sx937x_I2C_init(void)
{
    return i2c_add_driver(&sx937x_driver);
}
static void __exit sx937x_I2C_exit(void)
{
    i2c_del_driver(&sx937x_driver);
}

module_init(sx937x_I2C_init);
module_exit(sx937x_I2C_exit);

MODULE_AUTHOR("Semtech Corp. (http://www.semtech.com/)");
MODULE_DESCRIPTION("SX937x Capacitive Touch Controller Driver");
MODULE_LICENSE("GPL");
MODULE_VERSION("0.1");

static void sx93XX_schedule_work(psx93XX_t this, unsigned long delay)
{
    unsigned long flags;
    if (this)
    {
        dev_info(this->pdev, "sx93XX_schedule_work()\n");
        spin_lock_irqsave(&this->lock,flags);
        /* Stop any pending penup queues */
        cancel_delayed_work(&this->dworker);
        //after waiting for a delay, this put the job in the kernel-global workqueue. so no need to create new thread in work queue.
        schedule_delayed_work(&this->dworker,delay);
        spin_unlock_irqrestore(&this->lock,flags);
    }
    else
        printk(KERN_ERR "sx93XX_schedule_work, NULL psx93XX_t\n");
}

static irqreturn_t sx93XX_irq(int irq, void *pvoid)
{
    psx93XX_t this = 0;

    unsigned long delay = 0;
    if (pvoid)
    {
        this = (psx93XX_t)pvoid;
        if ((!this->get_nirq_low) || this->get_nirq_low())
        {
            delay = (mEnabled == 0) ? 500 : 0;
            printk(KERN_ERR "delay___ = %d\n",msecs_to_jiffies(delay));
            sx93XX_schedule_work(this,msecs_to_jiffies(delay));
        }
        else
        {
            dev_err(this->pdev, "sx93XX_irq - nirq read high\n");
        }
    }

    else
    {
        printk(KERN_ERR "sx93XX_irq, NULL pvoid\n");
    }
    return IRQ_HANDLED;
}

static void sx93XX_worker_func(struct work_struct *work)
{
    psx93XX_t this = 0;
    int status = 0;
    int counter = 0;
    u8 nirqLow = 0;
    if (work)
    {
        this = container_of(work,sx93XX_t,dworker.work);

        if (!this)
        {
            printk(KERN_ERR "sx93XX_worker_func, NULL sx93XX_t\n");
            return;
        }
        if (unlikely(this->useIrqTimer))
        {
            if ((!this->get_nirq_low) || this->get_nirq_low())
            {
                nirqLow = 1;
            }
        }
        /* since we are not in an interrupt don't need to disable irq. */
        status = this->refreshStatus(this);
        counter = -1;
        dev_info(this->pdev, "Worker - Refresh Status %d\n",status);

        while((++counter) < MAX_NUM_STATUS_BITS)   /* counter start from MSB */
        {
            if (((status>>counter) & 0x01) && (this->statusFunc[counter]))
            {
                dev_info(this->pdev, "SX937x Function Pointer Found. Calling\n");
                this->statusFunc[counter](this);
            }
        }
        if (unlikely(this->useIrqTimer && nirqLow))
        {
            /* Early models and if RATE=0 for newer models require a penup timer */
            /* Queue up the function again for checking on penup */
            sx93XX_schedule_work(this,msecs_to_jiffies(this->irqTimeout));
        }
    }
    else
    {
        printk(KERN_ERR "sx93XX_worker_func, NULL work_struct\n");
    }
}

int sx93XX_remove(psx93XX_t this)
{
    if (this)
    {
        cancel_delayed_work_sync(&this->dworker); /* Cancel the Worker Func */
        /*destroy_workqueue(this->workq); */
        free_irq(this->irq, this);
        kfree(this);
        return 0;
    }
    return -ENOMEM;
}
void sx93XX_suspend(psx93XX_t this)
{
    /*if (this)
        disable_irq(this->irq);*/
}
void sx93XX_resume(psx93XX_t this)
{
    /*if (this)
    {
        enable_irq(this->irq);
    }*/
}

int sx93XX_IRQ_init(psx93XX_t this)
{
    int err = 0;
    if (this && this->pDevice)
    {
        /* initialize spin lock */
        spin_lock_init(&this->lock);
        /* initialize worker function */
        INIT_DELAYED_WORK(&this->dworker, sx93XX_worker_func);
        /* initailize interrupt reporting */
        this->irq_disabled = 0;
        err = request_irq(this->irq, sx93XX_irq, IRQF_TRIGGER_FALLING,
                          this->pdev->driver->name, this);
        if (err)
        {
            dev_err(this->pdev, "irq %d busy?\n", this->irq);
            return err;
        }
        dev_info(this->pdev, "registered with irq (%d)\n", this->irq);
    }
    return -ENOMEM;
}
