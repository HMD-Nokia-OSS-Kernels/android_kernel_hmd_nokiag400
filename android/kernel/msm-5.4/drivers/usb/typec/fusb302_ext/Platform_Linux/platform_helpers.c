#include <linux/kernel.h>
#include <linux/stat.h>                                                         // File permission masks
#include <linux/types.h>                                                        // Kernel datatypes
#include <linux/i2c.h>                                                          // I2C access, mutex
#include <linux/errno.h>                                                        // Linux kernel error definitions
#include <linux/hrtimer.h>                                                      // hrtimer
#include <linux/workqueue.h>                                                    // work_struct, delayed_work
#include <linux/delay.h>                                                        // udelay, usleep_range, msleep
#include <linux/pm_wakeup.h>
#include <linux/of_device.h>
#include <linux/of_gpio.h>
#include <linux/gpio.h>
#include <linux/interrupt.h>
#include <linux/of_irq.h>
#include <linux/extcon.h>
#include <linux/extcon-provider.h>
#include "class-dual-role.h"
#include <linux/power_supply.h>
#include <linux/pm_wakeup.h>

#include "fusb30x_global.h"     // Chip structure access
#include "../core/core.h"               // Core access
#include "platform_helpers.h"

#include "../core/modules/HostComm.h"
#include "../core/Log.h"
#include "../core/Port.h"
#include "../core/PD_Types.h"           // State Log states
#include "../core/TypeC_Types.h"        // State Log states
#include "sysfs_header.h"
#include "../core/modules/observer.h"
#include "../core/platform.h"
#include <linux/version.h>
#include <uapi/linux/sched/types.h>
#include <linux/sched/clock.h>
#include <linux/regulator/consumer.h>
#include "../core/TypeC.h"
//#include "../../../../power/supply/qcom/pogo.h"
#define FUSB302B_ENABLE_LOG 1
#define FUSB_LOG(fmt, arg...)                                                 \
	{                                                                          \
		if (FUSB302B_ENABLE_LOG)                                                   \
			pr_err("FUSB302B : %s-%d : " fmt, __FUNCTION__ ,__LINE__,##arg);  \
		else {}                                                                \
	}

/*********************************************************************************************************************/
/*********************************************************************************************************************/
/********************************************        GPIO Interface         ******************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/
const char* FUSB_DT_INTERRUPT_INTN =    "fsc_interrupt_int_n";      // Name of the INT_N interrupt in the Device Tree
#define FUSB_DT_GPIO_INTN               "fairchild,int_b"           // Name of the Int_N GPIO pin in the Device Tree
#define FUSB_DT_GPIO_INTS               "fairchild_enable_int"      // Name of the pinctrl state
#define FUSB_DT_GPIO_VBUS_5V            "fairchild,vbus"            // Name of the VBus 5V GPIO pin in the Device Tree
#define FUSB_DT_GPIO_VBUS_OTHER         "fairchild,vbusOther"       // Name of the VBus Other GPIO pin in the Device Tree
#define FUSB_DT_GPIO_DISCHARGE          "fairchild,discharge"        // Name of the Discharge GPIO pin in the Device Tree

#ifdef FSC_DEBUG
#define FUSB_DT_GPIO_DEBUG_SM_TOGGLE    "fairchild,dbg_sm"          // Name of the debug State Machine toggle GPIO pin in the Device Tree
#endif  // FSC_DEBUG

extern void mmi_setup_pd_charger_up_input_voltage_current(void);
extern void mmi_charger_update_charging_status(void);
extern void mmi_discharger_and_notcharging(int chg_type_name, bool enable);

/* Internal forward declarations */
static irqreturn_t _fusb_isr_intn(int irq, void *dev_id);
// static void work_function(struct work_struct *work);
static enum hrtimer_restart fusb_sm_timer_callback(struct hrtimer *timer);

static void fusb_register_port(void);



static u8 g_pd_flag = 0;
static int g_cc_polarity = 0;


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


bool fusb_get_pd_flag(void)
{
	return g_pd_flag?1:0;
}
EXPORT_SYMBOL(fusb_get_pd_flag);

int fusb_typec_online_flag(void)
{
	return g_cc_polarity;
}
EXPORT_SYMBOL(fusb_typec_online_flag);


FSC_S32 fusb_InitializeGPIO(void)
{
    FSC_S32 ret = 0;
    struct device_node* node;
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
        return -ENOMEM;
    }
    /* Get our device tree node */
    node = chip->client->dev.of_node;

    /* Get our GPIO pins from the device tree, allocate them, and then set their direction (input/output) */
    chip->gpio_IntN = of_get_named_gpio(node, FUSB_DT_GPIO_INTN, 0);
    if (!gpio_is_valid(chip->gpio_IntN))
    {
        FUSB_LOG("Error: Could not get named GPIO for Int_N! Error code: %d\n", chip->gpio_IntN);
        return chip->gpio_IntN;
    }

    // Request our GPIO to reserve it in the system - this should help ensure we have exclusive access (not guaranteed)
    ret = gpio_request(chip->gpio_IntN, FUSB_DT_GPIO_INTN);
    if (ret < 0)
    {
        FUSB_LOG("Error: Could not request GPIO for Int_N! Error code: %d\n", ret);
        return ret;
    }

    ret = gpio_direction_input(chip->gpio_IntN);
    if (ret < 0)
    {
        FUSB_LOG("Error: Could not set GPIO direction to input for Int_N! Error code: %d\n", ret);
        return ret;
    }

#ifdef FSC_DEBUG
    /* Export to sysfs */
    gpio_export(chip->gpio_IntN, false);
    gpio_export_link(&chip->client->dev, FUSB_DT_GPIO_INTN, chip->gpio_IntN);
#endif // FSC_DEBUG

#ifdef CONFIG_PINCTRL
    chip->pinctrl_int = devm_pinctrl_get(&chip->client->dev);
    if (IS_ERR(chip->pinctrl_int)) {
        FUSB_LOG("Error: Could not find/create pinctrl for Int_N!\n");
        return -EINVAL;
    }
    chip->pinctrl_state_int = pinctrl_lookup_state(chip->pinctrl_int,
		FUSB_DT_GPIO_INTS);
    if (IS_ERR(chip->pinctrl_state_int)) {
        FUSB_LOG("Error: Could not find  pinctrl enable state for Int_N!\n");
        return -EINVAL;
    }
    ret = pinctrl_select_state(chip->pinctrl_int, chip->pinctrl_state_int);
    if (ret) {
        FUSB_LOG("Error: Could not set enable state for Int_N! Error code : %d\n",
            ret);
        return ret;
    }
#endif

    FUSB_LOG("INT_N GPIO initialized as pin '%d'\n", chip->gpio_IntN);

    //modfied by zjb
    // // VBus 5V
    // chip->gpio_VBus5V = of_get_named_gpio(node, FUSB_DT_GPIO_VBUS_5V, 0);
    // if (!gpio_is_valid(chip->gpio_VBus5V))
    // {
    //     FUSB_LOG("Error: Could not get named GPIO for VBus5V! Error code: %d\n", chip->gpio_VBus5V);
    //     fusb_GPIO_Cleanup();
    //     return chip->gpio_VBus5V;
    // }

    // // Request our GPIO to reserve it in the system - this should help ensure we have exclusive access (not guaranteed)
    // ret = gpio_request(chip->gpio_VBus5V, FUSB_DT_GPIO_VBUS_5V);
    // if (ret < 0)
    // {
    //     FUSB_LOG("Error: Could not request GPIO for VBus5V! Error code: %d\n", ret);
    //     return ret;
    // }

    // ret = gpio_direction_output(chip->gpio_VBus5V, 0);
    // if (ret < 0)
    // {
    //     FUSB_LOG("Error: Could not set GPIO direction to output for VBus5V! Error code: %d\n", ret);
    //     fusb_GPIO_Cleanup();
    //     return ret;
    // }
    //
    // #ifdef FSC_DEBUG
    //     // Export to sysfs
    //     gpio_export(chip->gpio_VBus5V, false);
    //     gpio_export_link(&chip->client->dev, FUSB_DT_GPIO_VBUS_5V, chip->gpio_VBus5V);
    // #endif // FSC_DEBUG
    //
    //FUSB_LOG("VBus 5V initialized as pin '%d' and is set to '%d'\n", chip->gpio_VBus5V, chip->gpio_VBus5V_value ? 1 : 0);

#ifdef FSC_DEBUG
    // State Machine Debug Notification
    // Optional GPIO - toggles each time the state machine is called
    chip->dbg_gpio_StateMachine = of_get_named_gpio(node, FUSB_DT_GPIO_DEBUG_SM_TOGGLE, 0);
    if (!gpio_is_valid(chip->dbg_gpio_StateMachine))
    {
        // Soft fail - provide a warning, but don't quit because we don't really need this VBus if only using VBus5v
        FUSB_LOG("Warning: Could not get GPIO for Debug GPIO! Error code: %d\n", chip->dbg_gpio_StateMachine);
    }
    else
    {
        // Request our GPIO to reserve it in the system - this should help ensure we have exclusive access (not guaranteed)
        ret = gpio_request(chip->dbg_gpio_StateMachine, FUSB_DT_GPIO_DEBUG_SM_TOGGLE);
        if (ret < 0)
        {
            FUSB_LOG("Error: Could not request GPIO for Debug GPIO! Error code: %d\n", ret);
            return ret;
        }

        ret = gpio_direction_output(chip->dbg_gpio_StateMachine, chip->dbg_gpio_StateMachine_value);
        if (ret != 0)
        {
            FUSB_LOG("Error: Could not set GPIO direction to output for Debug GPIO! Error code: %d\n", ret);
            return ret;
        }
        else
        {
            FUSB_LOG("Debug GPIO initialized as pin '%d' and is set to '%d'\n", chip->dbg_gpio_StateMachine, chip->dbg_gpio_StateMachine_value ? 1 : 0);

        }

        // Export to sysfs
        gpio_export(chip->dbg_gpio_StateMachine, true); // Allow direction to change to provide max debug flexibility
        gpio_export_link(&chip->client->dev, FUSB_DT_GPIO_DEBUG_SM_TOGGLE, chip->dbg_gpio_StateMachine);
    }
#endif  // FSC_DEBUG


	ret = of_property_read_u8(node, "fusb,usb-extern-pd", &g_pd_flag);
	FUSB_LOG("fusb,usb-extern-pd:[%d] [%d] \n", g_pd_flag, ret);


    return 0;   // Success!
}

void fusb_GPIO_Set_VBus5v(FSC_BOOL set)
{
#if 0
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
    }

    // GPIO must be valid by this point
    if (gpio_cansleep(chip->gpio_VBus5V))
    {
        /*
         * If your system routes GPIO calls through a queue of some kind, then
         * it may need to be able to sleep. If so, this call must be used.
         */
        gpio_set_value_cansleep(chip->gpio_VBus5V, set ? 1 : 0);
    }
    else
    {
        gpio_set_value(chip->gpio_VBus5V, set ? 1 : 0);
    }
    chip->gpio_VBus5V_value = set;

    FUSB_LOG("VBus 5V set to: %d\n", chip->gpio_VBus5V_value ? 1 : 0);
#endif
}

void fusb_GPIO_Set_VBusOther(FSC_BOOL set)
{
#if 0
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
    }

    // Only try to set if feature is enabled, otherwise just fake it
    if (gpio_is_valid(chip->gpio_VBusOther))
    {
        /*
        * If your system routes GPIO calls through a queue of some kind, then
        * it may need to be able to sleep. If so, this call must be used.
        */
        if (gpio_cansleep(chip->gpio_VBusOther))
        {
            gpio_set_value_cansleep(chip->gpio_VBusOther, set ? 1 : 0);
        }
        else
        {
            gpio_set_value(chip->gpio_VBusOther, set ? 1 : 0);
        }
    }
    chip->gpio_VBusOther_value = set;
#endif
}

FSC_BOOL fusb_GPIO_Get_VBus5v(void)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
        return false;
    }

    if (!gpio_is_valid(chip->gpio_VBus5V))
    {
        FUSB_LOG("Error: VBus 5V pin invalid! Pin value: %d\n", chip->gpio_VBus5V);
    }

    return chip->gpio_VBus5V_value;
}

FSC_BOOL fusb_GPIO_Get_VBusOther(void)
{
#if 0
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
        return false;
    }

    return chip->gpio_VBusOther_value;
#endif
    return true;
}

void fusb_GPIO_Set_Discharge(FSC_BOOL set)
{
#if 0
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
    }

    // GPIO must be valid by this point
    if (gpio_cansleep(chip->gpio_Discharge))
    {
        /*
         * If your system routes GPIO calls through a queue of some kind, then
         * it may need to be able to sleep. If so, this call must be used.
         */
        gpio_set_value_cansleep(chip->gpio_Discharge, set ? 1 : 0);
    }
    else
    {
        gpio_set_value(chip->gpio_Discharge, set ? 1 : 0);
    }
    chip->gpio_Discharge_value = set;

    FUSB_LOG("Discharge set to: %d\n", chip->gpio_Discharge_value ? 1 : 0);
#endif
}

FSC_BOOL fusb_GPIO_Get_IntN(void)
{
    FSC_S32 ret = 0;
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
        return false;
    }
    else
    {
        /*
        * If your system routes GPIO calls through a queue of some kind, then
        * it may need to be able to sleep. If so, this call must be used.
        */
        if (gpio_cansleep(chip->gpio_IntN))
        {
            ret = !gpio_get_value_cansleep(chip->gpio_IntN);
        }
        else
        {
            ret = !gpio_get_value(chip->gpio_IntN); // Int_N is active low
        }
        return (ret != 0);
    }
}

#ifdef FSC_DEBUG
void dbg_fusb_GPIO_Set_SM_Toggle(FSC_BOOL set)
{
#if 0
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
    }

    if (gpio_is_valid(chip->dbg_gpio_StateMachine))
    {
        /*
        * If your system routes GPIO calls through a queue of some kind, then
        * it may need to be able to sleep. If so, this call must be used.
        */
        if (gpio_cansleep(chip->dbg_gpio_StateMachine))
        {
            gpio_set_value_cansleep(chip->dbg_gpio_StateMachine, set ? 1 : 0);
        }
        else
        {
            gpio_set_value(chip->dbg_gpio_StateMachine, set ? 1 : 0);
        }
        chip->dbg_gpio_StateMachine_value = set;
    }
#endif
}

FSC_BOOL dbg_fusb_GPIO_Get_SM_Toggle(void)
{
#if 0
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
        return false;
    }
    return chip->dbg_gpio_StateMachine_value;
#endif
    return true;
}
#endif  // FSC_DEBUG

void fusb_GPIO_Cleanup(void)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
        return;
    }

    if (gpio_is_valid(chip->gpio_IntN) && chip->gpio_IntN_irq != -1)    // -1 indicates that we don't have an IRQ to free
    {
        devm_free_irq(&chip->client->dev, chip->gpio_IntN_irq, chip);
    }

    wakeup_source_trash(&chip->otg_wakelock);

    wakeup_source_trash(&chip->fusb302_wakelock);

    if (gpio_is_valid(chip->gpio_IntN) >= 0)
    {
#ifdef FSC_DEBUG
        gpio_unexport(chip->gpio_IntN);
#endif // FSC_DEBUG

        gpio_free(chip->gpio_IntN);
    }

    if (gpio_is_valid(chip->gpio_VBus5V) >= 0)
    {
#ifdef FSC_DEBUG
        gpio_unexport(chip->gpio_VBus5V);
#endif // FSC_DEBUG

        gpio_free(chip->gpio_VBus5V);
    }

    if (gpio_is_valid(chip->gpio_VBusOther) >= 0)
    {
        gpio_free(chip->gpio_VBusOther);
    }

#ifdef FSC_DEBUG
    if (gpio_is_valid(chip->dbg_gpio_StateMachine) >= 0)
    {
        gpio_unexport(chip->dbg_gpio_StateMachine);
        gpio_free(chip->dbg_gpio_StateMachine);
    }
#endif  // FSC_DEBUG
}

/*********************************************************************************************************************/
/*********************************************************************************************************************/
/********************************************         I2C Interface         ******************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/
FSC_BOOL fusb_I2C_WriteData(FSC_U8 address, FSC_U8 length, FSC_U8* data)
{
    FSC_S32 i = 0;
    FSC_S32 ret = 0;

    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (chip == NULL || chip->client == NULL || data == NULL)
    {
        FUSB_LOG("Error: %s is NULL!\n",(chip == NULL ? "Internal chip structure"
                : (chip->client == NULL ? "I2C Client"
                    : "Write data buffer")));
        return FALSE;
    }

    mutex_lock(&chip->lock);

    // Retry on failure up to the retry limit
    for (i = 0; i <= chip->numRetriesI2C; i++)
    {
        ret = i2c_smbus_write_i2c_block_data(chip->client, address,
            length, data);

        if (ret < 0)
        {
            // Errors report as negative
            FUSB_LOG("I2C error block writing byte data. Address: '0x%02x', Return: '%d'.  Attempt #%d / %d...\n",
                address, ret, i, chip->numRetriesI2C);
        }
        else
        {
            // Successful i2c writes should always return 0
            break;
        }
    }

    mutex_unlock(&chip->lock);

    return (ret >= 0);
}

FSC_BOOL fusb_I2C_ReadData(FSC_U8 address, FSC_U8* data)
{
    FSC_S32 i = 0;
    FSC_S32 ret = 0;

    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (chip == NULL || chip->client == NULL || data == NULL)
    {
        FUSB_LOG("Error: %s is NULL!\n",
            (chip == NULL ? "Internal chip structure"
                : (chip->client == NULL ? "I2C Client"
                    : "read data buffer")));
        return FALSE;
    }

    mutex_lock(&chip->lock);

    // Retry on failure up to the retry limit
    for (i = 0; i <= chip->numRetriesI2C; i++)
    {
        // Read a byte of data from address
        ret = i2c_smbus_read_byte_data(chip->client, (u8)address);

        if (ret < 0)
        {
            // Errors report as a negative 32-bit value
            FUSB_LOG("I2C error reading byte data. Address: '0x%02x', Return: '%d'.  Attempt #%d / %d...\n",
                address, ret, i, chip->numRetriesI2C);
        }
        else
        {
            // On success, the low 8-bits holds the byte read from the device
            *data = (FSC_U8)ret;
            break;
        }
    }

    mutex_unlock(&chip->lock);

    return (ret >= 0);
}

FSC_BOOL fusb_I2C_ReadBlockData(FSC_U8 address, FSC_U8 length, FSC_U8* data)
{
    FSC_S32 i = 0;
    FSC_S32 ret = 0;

    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (chip == NULL || chip->client == NULL || data == NULL)
    {
        FUSB_LOG("Error: %s is NULL!\n",(chip == NULL ? "Internal chip structure"
                : (chip->client == NULL ? "I2C Client"
                    : "block read data buffer")));
        return FALSE;
    }

    mutex_lock(&chip->lock);

    // Retry on failure up to the retry limit
    for (i = 0; i <= chip->numRetriesI2C; i++)
    {
        // Read a block of byte data from address
        ret = i2c_smbus_read_i2c_block_data(chip->client, (u8)address,
            (u8)length, (u8*)data);

        if (ret < 0)
        {
            // Errors report as a negative 32-bit value
            FUSB_LOG("I2C error block reading byte data. Address: '0x%02x', Return: '%d'.  Attempt #%d / %d...\n",
                address, ret, i, chip->numRetriesI2C);
        }
        else if (ret != length)
        {
            // Slave didn't provide the full read response
            FUSB_LOG("Error: Block read request of %u bytes truncated to %u bytes.\n",
                length, I2C_SMBUS_BLOCK_MAX);
        }
        else
        {
            // Success, don't retry
            break;
        }
    }

    mutex_unlock(&chip->lock);

    return (ret == length);
}


/*********************************************************************************************************************/
/*********************************************************************************************************************/
/********************************************        Timer Interface        ******************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/

/*******************************************************************************
* Function:        _fusb_TimerHandler
* Input:           timer: hrtimer struct to be handled
* Return:          HRTIMER_RESTART to restart the timer, or HRTIMER_NORESTART otherwise
* Description:     Ticks state machine timer counters and rearms itself
********************************************************************************/

// Get the max value that we can delay in 10us increments at compile time
static const FSC_U32 MAX_DELAY_10US = (UINT_MAX / 10);
void fusb_Delay10us(FSC_U32 delay10us)
{
    FSC_U32 us = 0;
    if (delay10us > MAX_DELAY_10US)
    {
        FUSB_LOG("Error: Delay of '%u' is too long! Must be less than '%u'.\n", delay10us, MAX_DELAY_10US);
        return;
    }

    us = delay10us * 10;                                    // Convert to microseconds (us)

    if (us <= 10)                                           // Best practice is to use udelay() for < ~10us times
    {
        udelay(us);                                         // BLOCKING delay for < 10us
    }
    else if (us < 20000)                                    // Best practice is to use usleep_range() for 10us-20ms
    {
        // TODO - optimize this range, probably per-platform
        usleep_range(us, us + (us / 10));                   // Non-blocking sleep for at least the requested time, and up to the requested time + 10%
    }
    else                                                    // Best practice is to use msleep() for > 20ms
    {
        msleep(us / 1000);                                  // Convert to ms. Non-blocking, low-precision sleep
    }
}

/*******************************************************************************
* Function:        fusb_Sysfs_Handle_Read
* Input:           output: Buffer to which the output will be written
* Return:          Number of chars written to output
* Description:     Reading this file will output the most recently saved hostcomm output buffer
* NOTE: Not used right now - separate functions for state logs.
********************************************************************************/
#define FUSB_MAX_BUF_SIZE 256   // Arbitrary temp buffer for parsing out driver data to sysfs

/* Reinitialize the FUSB302 */
static ssize_t _fusb_Sysfs_Reinitialize_fusb302(struct device* dev, struct device_attribute* attr, char* buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (chip == NULL)
    {
        return sprintf(buf, "FUSB302 Error: Internal chip structure pointer is NULL!\n");
    }

    /* Make sure that we are doing this in a thread-safe manner */
    /* Waits for current IRQ handler to return, then disables it */
    disable_irq(chip->gpio_IntN_irq);

    core_initialize(&chip->port, 0x00);
    FUSB_LOG("Core is initialized!\n");
    core_enable_typec(&chip->port, TRUE);
    FUSB_LOG("Type-C State Machine is enabled!\n");

    enable_irq(chip->gpio_IntN_irq);

    return sprintf(buf, "FUSB302 Reinitialized!\n");
}

// Define our device attributes to export them to sysfs
static DEVICE_ATTR(reinitialize, S_IRUSR | S_IRGRP | S_IROTH, _fusb_Sysfs_Reinitialize_fusb302, NULL);

#ifdef FSC_DEBUG
static ssize_t hcom_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    FSC_U8 *outBuf = HCom_OutBuf();
    memcpy(buf, outBuf, HCMD_SIZE);
    return HCMD_SIZE;
}

static ssize_t hcom_store(struct device *dev, struct device_attribute *attr,
        const char *buf, size_t count)
{
    FSC_U8 *inBuf  = HCom_InBuf();
    memcpy(inBuf, buf, HCMD_SIZE);
    HCom_Process();
    return HCMD_SIZE;
}
#endif /* FSC_DEBUG */

static ssize_t typec_state_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (chip->port.ConnState < NUM_TYPEC_STATES) {
        return sprintf(buf, "%d %s\n", chip->port.ConnState,
                TYPEC_STATE_TBL[chip->port.ConnState]);
    }
    return 0;
}

static ssize_t pe_state_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (chip->port.PolicyState < NUM_PE_STATES) {
        return sprintf(buf, "%d %s\n", chip->port.PolicyState,
                PE_STATE_TBL[chip->port.PolicyState]);
    }
    return 0;
}

static ssize_t port_type_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    return sprintf(buf, "%d\n", chip->port.PortConfig.PortType);
}

static ssize_t cc_term_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();

    return sprintf(buf, "%s\n", CC_TERM_TBL[chip->port.CCTerm % NUM_CC_TERMS]);
}

static ssize_t vconn_term_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();

    return sprintf(buf, "%s\n", CC_TERM_TBL[chip->port.VCONNTerm % NUM_CC_TERMS]);
}

static ssize_t cc_pin_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();

    return sprintf(buf, "%s\n",
        (chip->port.CCPin == CC1) ? "CC1" :
        (chip->port.CCPin == CC2) ? "CC2" : "None");
}

static ssize_t pwr_role_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    return sprintf(buf, "%s\n",
        chip->port.PolicyIsSource == TRUE ? "Source" : "Sink");
}

static ssize_t data_role_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    return sprintf(buf, "%s\n",
        chip->port.PolicyIsDFP == TRUE ? "DFP" : "UFP");
}

static ssize_t vconn_source_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    return sprintf(buf, "%d\n", chip->port.IsVCONNSource);
}

static ssize_t pe_enabled_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    return sprintf(buf, "%d\n", chip->port.USBPDEnabled);
}

static ssize_t pe_enabled_store(struct device *dev, struct device_attribute *attr,
        const char *buf, size_t count)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    int enabled;
    if (sscanf(buf, "%d", &enabled)) {
        chip->port.USBPDEnabled = enabled;
    }
    return count;
}

static ssize_t pd_specrev_show(struct device *dev, struct device_attribute *attr, char *buf)
{
#if 0
    struct fusb30x_chip* chip = fusb30x_GetChip();
    int len = 0;
    switch(chip->port.PdRevContract) {
    case USBPDSPECREV1p0:
        len = sprintf(buf, "1\n");
        break;
    case USBPDSPECREV2p0:
        len = sprintf(buf, "2\n");
        break;
    case USBPDSPECREV3p0:
        len = sprintf(buf, "3\n");
        break;
    default:
        len = sprintf(buf, "Unknown\n");
        break;
    }
#endif
    int len = 0;
    len = sprintf(buf, "3\n");
    return len;
}

static ssize_t sink_op_power_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    return sprintf(buf, "%d\n", chip->port.PortConfig.SinkRequestOpPower);
}

static ssize_t sink_op_power_store(struct device *dev, struct device_attribute *attr,
        const char *buf, size_t count)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    int op_pwr;
    if (sscanf(buf, "%d", &op_pwr)) {
        chip->port.PortConfig.SinkRequestOpPower = op_pwr;
    }
    return count;
}

static ssize_t sink_max_power_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    return sprintf(buf, "%d\n", chip->port.PortConfig.SinkRequestMaxPower);
}

static ssize_t sink_max_power_store(struct device *dev, struct device_attribute *attr,
        const char *buf, size_t count)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    int snk_pwr;
    if (sscanf(buf, "%d", &snk_pwr)) {
        chip->port.PortConfig.SinkRequestMaxPower = snk_pwr;
    }
    return count;
}

static ssize_t src_current_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    return sprintf(buf, "%d\n", chip->port.SourceCurrent);
}

static ssize_t src_current_store(struct device *dev, struct device_attribute *attr,
        const char *buf, size_t count)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    int src_cur;
    if (sscanf(buf, "%d", &src_cur)) {
        core_set_advertised_current(&chip->port, src_cur);
    }
    return count;
}

static ssize_t snk_current_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    return sprintf(buf, "%d\n", chip->port.SinkCurrent);
}

static ssize_t snk_current_store(struct device *dev, struct device_attribute *attr,
        const char *buf, size_t count)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    int amp;
    if (sscanf(buf, "%d", &amp)) {
        chip->port.SinkCurrent = amp;
    }

    return count;
}

static ssize_t acc_support_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    return sprintf(buf, "%d\n", chip->port.PortConfig.audioAccSupport);
}

static ssize_t acc_support_store(struct device *dev, struct device_attribute *attr,
        const char *buf, size_t count)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (buf[0] == '1') {
        chip->port.PortConfig.audioAccSupport = TRUE;
    } else if (buf[0] == '0') {
        chip->port.PortConfig.audioAccSupport = FALSE;
    }
    return count;
}

static ssize_t src_pref_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    return sprintf(buf, "%d\n", chip->port.PortConfig.SrcPreferred);
}

static ssize_t src_pref_store(struct device *dev, struct device_attribute *attr,
        const char *buf, size_t count)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (buf[0] == '1') {
        chip->port.PortConfig.SrcPreferred = TRUE;
        chip->port.PortConfig.SnkPreferred = FALSE;
    } else if (buf[0] == '0'){
        chip->port.PortConfig.SrcPreferred = FALSE;
    }
    return count;
}

static ssize_t snk_pref_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    return sprintf(buf, "%d\n", chip->port.PortConfig.SnkPreferred);
}

static ssize_t snk_pref_store(struct device *dev, struct device_attribute *attr,
        const char *buf, size_t count)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (buf[0] == '1') {
        chip->port.PortConfig.SnkPreferred = TRUE;
        chip->port.PortConfig.SrcPreferred = FALSE;
    } else if (buf[0] == '0'){
        chip->port.PortConfig.SnkPreferred = FALSE;
    }

    return count;
}

#ifdef FSC_DEBUG
static DEVICE_ATTR(hostcom, S_IRUGO | S_IWUSR, hcom_show, hcom_store);
#endif /* FSC_DEBUG */

static DEVICE_ATTR(typec_state, S_IRUGO | S_IWUSR, typec_state_show, 0);
static DEVICE_ATTR(port_type, S_IRUGO | S_IWUSR, port_type_show, 0);
static DEVICE_ATTR(cc_term, S_IRUGO | S_IWUSR, cc_term_show, 0);
static DEVICE_ATTR(vconn_term, S_IRUGO | S_IWUSR, vconn_term_show, 0);
static DEVICE_ATTR(cc_pin, S_IRUGO | S_IWUSR, cc_pin_show, 0);

static DEVICE_ATTR(pe_state, S_IRUGO | S_IWUSR, pe_state_show, 0);
static DEVICE_ATTR(pe_enabled, S_IRUGO | S_IWUSR, pe_enabled_show, pe_enabled_store);
static DEVICE_ATTR(pwr_role, S_IRUGO | S_IWUSR, pwr_role_show, 0);
static DEVICE_ATTR(data_role, S_IRUGO | S_IWUSR, data_role_show, 0);
static DEVICE_ATTR(pd_specrev, S_IRUGO | S_IWUSR, pd_specrev_show, 0);
static DEVICE_ATTR(vconn_source, S_IRUGO | S_IWUSR, vconn_source_show, 0);

static DEVICE_ATTR(sink_op_power, S_IRUGO | S_IWUSR, sink_op_power_show, sink_op_power_store);
static DEVICE_ATTR(sink_max_power, S_IRUGO | S_IWUSR, sink_max_power_show, sink_max_power_store);

static DEVICE_ATTR(src_current, S_IRUGO | S_IWUSR, src_current_show, src_current_store);
static DEVICE_ATTR(sink_current, S_IRUGO | S_IWUSR, snk_current_show, snk_current_store);

static DEVICE_ATTR(acc_support, S_IRUGO | S_IWUSR, acc_support_show, acc_support_store);
static DEVICE_ATTR(src_pref, S_IRUGO | S_IWUSR, src_pref_show, src_pref_store);
static DEVICE_ATTR(sink_pref, S_IRUGO | S_IWUSR, snk_pref_show, snk_pref_store);

static struct attribute *fusb302_sysfs_attrs[] = {
    &dev_attr_reinitialize.attr,
#ifdef FSC_DEBUG
    &dev_attr_hostcom.attr,
#endif /* FSC_DEBUG */
    &dev_attr_typec_state.attr,
    &dev_attr_port_type.attr,
    &dev_attr_cc_term.attr,
    &dev_attr_vconn_term.attr,
    &dev_attr_cc_pin.attr,
    &dev_attr_pe_state.attr,
    &dev_attr_pe_enabled.attr,
    &dev_attr_pwr_role.attr,
    &dev_attr_data_role.attr,
    &dev_attr_pd_specrev.attr,
    &dev_attr_vconn_source.attr,
    &dev_attr_sink_op_power.attr,
    &dev_attr_sink_max_power.attr,
    &dev_attr_src_current.attr,
    &dev_attr_sink_current.attr,
    &dev_attr_acc_support.attr,
    &dev_attr_src_pref.attr,
    &dev_attr_sink_pref.attr,
    NULL
};

static struct attribute_group fusb302_sysfs_attr_grp = {
    .name = "control",
    .attrs = fusb302_sysfs_attrs,
};

void fusb_Sysfs_Init(void)
{
    FSC_S32 ret = 0;
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (chip == NULL)
    {
        FUSB_LOG("Chip structure is null!\n");
        return;
    }

#ifdef FSC_DEBUG
    HCom_Init(&chip->port, 1);
#endif /* FSC_DEBUG */

    /* create attribute group for accessing the FUSB302 */
    ret = sysfs_create_group(&chip->client->dev.kobj, &fusb302_sysfs_attr_grp);
    if (ret)
    {
        FUSB_LOG("Error creating sysfs attributes!\n");
    }
}

/*********************************************************************************************************************/
/*********************************************************************************************************************/
/********************************************        Driver Helpers         ******************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/
void fusb_InitializeCore(void)
{
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
        return;
    }


    fusb_register_port();


    core_initialize(&chip->port, 0x00);
	chip->during_port_type_swap = FALSE;
    chip->during_drpr_swap = FALSE;
    FUSB_LOG("Core is initialized!\n");
}

FSC_BOOL fusb_IsDeviceValid(void)
{
    FSC_U8 val = 0;
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
        return FALSE;
    }

    // Test to see if we can do a successful I2C read
    if (!fusb_I2C_ReadData((FSC_U8)0x01, &val))
    {
        FUSB_LOG("Error: Could not communicate with device over I2C!\n");
        return FALSE;
    }
    FUSB_LOG("FUSB302B ChipId is 0x%2x\n", val);
    return TRUE;
}

FSC_BOOL fusb_reset(void)
{
    FSC_U8 val = 1;
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
        return FALSE;
    }

    // Reset the FUSB302 and including the I2C registers to their default value.
    if (fusb_I2C_WriteData((FSC_U8)0x0C, 1, &val) == FALSE)
    {
        FUSB_LOG("Error: Could not communicate with device over I2C!\n");
        return FALSE;
    }
    return TRUE;
}
#ifndef USE_QUEUE_WORK
static void fusb302_irq_work_handler(struct kthread_work *work);
#else
static void work_function(struct work_struct *work);
#endif
void fusb_InitChipData(void)
{
#ifndef USE_QUEUE_WORK
    struct sched_param param = { .sched_priority = MAX_RT_PRIO - 1 };
#endif
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (chip == NULL)
    {
        FUSB_LOG("Chip structure is null!\n");
        return;
    }

#ifdef FSC_DEBUG
    chip->dbgTimerTicks = 0;
    chip->dbgTimerRollovers = 0;
    chip->dbgSMTicks = 0;
    chip->dbgSMRollovers = 0;
    chip->dbg_gpio_StateMachine = -1;
    chip->dbg_gpio_StateMachine_value = false;
#endif  // FSC_DEBUG

    /* GPIO Defaults */
    chip->gpio_VBus5V = -1;
    chip->gpio_VBus5V_value = false;
    chip->gpio_VBusOther = -1;
    chip->gpio_VBusOther_value = false;
    chip->gpio_IntN = -1;

    /* DPM Setup - TODO - Not the best place for this. */
    chip->port.PortID = 0;
    DPM_Init(&chip->dpm);
    DPM_AddPort(chip->dpm, &chip->port);
    chip->port.dpm = chip->dpm;

    chip->gpio_IntN_irq = -1;

    /* I2C Configuration */
    chip->InitDelayMS = INIT_DELAY_MS;                                              // Time to wait before device init
    chip->numRetriesI2C = RETRIES_I2C;                                              // Number of times to retry I2C reads and writes
    chip->use_i2c_blocks = false;                                                   // Assume failure
#ifdef USE_QUEUE_WORK
    /* Worker thread setup */
    INIT_WORK(&chip->sm_worker, work_function);
#else
	kthread_init_worker(&chip->irq_worker);
	chip->irq_worker_task = kthread_run(kthread_worker_fn,
			&chip->irq_worker, "%s", "fusb302kthrd");
	if (IS_ERR(chip->irq_worker_task)) {
		pr_err("Error: Could not create tcpc task\n");
		return;
	}
	sched_setscheduler(chip->irq_worker_task, SCHED_FIFO, &param);
	kthread_init_work(&chip->irq_work,fusb302_irq_work_handler);
#endif
    chip->queued = FALSE;

#ifdef USE_QUEUE_WORK
    chip->highpri_wq = alloc_workqueue("FUSB WQ", WQ_HIGHPRI|WQ_UNBOUND, 1);
    if (chip->highpri_wq == NULL)
    {
        FUSB_LOG("Unable to allocate new work queue!\n");
        return;
    }
#endif
    /* HRTimer Setup */
    hrtimer_init(&chip->sm_timer, CLOCK_MONOTONIC, HRTIMER_MODE_ABS);
    chip->sm_timer.function = fusb_sm_timer_callback;
}


//Add interface for kernel 5.4
static int usbpd_typec_dr_set(struct typec_port *port,
				enum typec_data_role role)
{
	struct fusb30x_chip* chip = fusb30x_GetChip();
	if (chip->during_drpr_swap)
		return 0;

	pr_info("Setting data role to %d, old data role:%d\n", role, chip->port.PolicyIsDFP );

	if (role == TYPEC_HOST) {
		if (chip->port.PolicyIsDFP == FALSE) {
			if (chip->port.PolicyState == peSinkReady) {
				SetPEState(&chip->port, peSinkSendDRSwap);
			} else if (chip->port.PolicyState == peSourceReady) {
				SetPEState(&chip->port, peSourceSendDRSwap);
			}
			chip->port.PEIdle = FALSE;
#ifdef USE_QUEUE_WORK
            queue_work(chip->highpri_wq, &chip->sm_worker);
#else
			kthread_queue_work(&chip->irq_worker, &chip->irq_work);
#endif
			pr_err("FUSB %s-%d: run to host SendDRSwap\n", __func__, __LINE__);
		}
	} else if (role == TYPEC_DEVICE) {
		if (chip->port.PolicyIsDFP == TRUE) {
			if (chip->port.PolicyState == peSinkReady) {
				SetPEState(&chip->port, peSinkSendDRSwap);
			} else if (chip->port.PolicyState == peSourceReady) {
				SetPEState(&chip->port, peSourceSendDRSwap);
			}
			chip->port.PEIdle = FALSE;
#ifdef USE_QUEUE_WORK
            queue_work(chip->highpri_wq, &chip->sm_worker);
#else
			kthread_queue_work(&chip->irq_worker, &chip->irq_work);
#endif
			pr_err("FUSB %s-%d: run to device---SendDRSwap\n", __func__, __LINE__);
		}

	} else {
		pr_err("invalid role\n");
		return -EINVAL;
	}
	return 0;
}

static int usbpd_typec_pr_set(struct typec_port *port,
				enum typec_role role)
{
	struct fusb30x_chip* chip = fusb30x_GetChip();
	if (chip->during_drpr_swap)
		return 0;
	pr_info("Setting power role to %d\n", role);

	if (role == TYPEC_SOURCE) {
		if (chip->port.PolicyState == peSinkReady) {
			SetPEState(&chip->port, peSinkSendPRSwap);
			chip->port.PEIdle = FALSE;
#ifdef USE_QUEUE_WORK
            queue_work(chip->highpri_wq, &chip->sm_worker);
#else
			kthread_queue_work(&chip->irq_worker, &chip->irq_work);
#endif
			pr_err("FUSB %s: run peSourceSendPRSwap SOR\n", __func__);
		}
	} else if (role == TYPEC_SINK) {
		if (chip->port.PolicyState == peSourceReady){
			SetPEState(&chip->port, peSourceSendPRSwap);
			chip->port.PEIdle = FALSE;
#ifdef USE_QUEUE_WORK
            queue_work(chip->highpri_wq, &chip->sm_worker);
#else
			kthread_queue_work(&chip->irq_worker, &chip->irq_work);
#endif
			pr_err("FUSB %s: run peSourceSendPRSwap SINK\n", __func__);
		}
	} else {
		pr_err("invalid role\n");
		return -EINVAL;
	}
	return 0;
}

static int usbpd_typec_port_type_set(struct typec_port *port,
				enum typec_port_type type)
{
	struct fusb30x_chip* chip = fusb30x_GetChip();

	pr_info("Setting mode to %d\n", type);

	if (type == TYPEC_PORT_DRP){
        if(chip->during_port_type_swap){
        /*chip->port.PortConfig.PortType = USBTypeC_DRP;
        switch (chip->typec_port.prefer_role)
        {
            case TYPE_SINK:
            chip->port.PortConfig.SnkPreferred = TRUE;
            break;
            case TYPE_SOURCE:
            chip->port.PortConfig.SrcPreferred = TRUE;
            break;
            default:
            break;
        }*/
        chip->port.PortConfig = chip->bak_port_config;
        if (chip->port.PortConfig.SnkPreferred)
            core_set_try_snk(&chip->port);
        else if(chip->port.PortConfig.SrcPreferred)
            core_set_try_src(&chip->port);
        else
            core_set_drp(&chip->port);
        }
        return 0;
    }
	/*
	 * Forces disconnect on CC and re-establishes connection.
	 * This does not use PD-based PR/DR swap
	 */
	chip->during_port_type_swap = TRUE;
	chip->bak_port_config = chip->port.PortConfig;

    if (type == TYPEC_PORT_SNK)
        core_set_try_snk(&chip->port);
    else if (type == TYPEC_PORT_SRC)
        core_set_try_src(&chip->port);
	return 0;
}

static struct typec_operations tcpc_ops = {
	.dr_set = usbpd_typec_dr_set,
	.pr_set = usbpd_typec_pr_set,
	.port_type_set = usbpd_typec_port_type_set,
};

static void fusb_register_port(void)
{
	struct fusb30x_chip* chip = fusb30x_GetChip();
	chip->typec_caps.type = TYPEC_PORT_DRP;
	chip->typec_caps.data = TYPEC_PORT_DRD;
	chip->typec_caps.revision = 0x0130;
	chip->typec_caps.pd_revision = 0x0300;
	chip->partner_desc.identity = &chip->partner_identity;
	chip->typec_caps.ops = &tcpc_ops;
	chip->typec_port = typec_register_port(&chip->client->dev, &chip->typec_caps);
}

void fusb_register_partner(struct fusb30x_chip* chip)
{
	if (!chip->partner) {
		memset(&chip->partner_identity, 0, sizeof(chip->partner_identity));
		chip->partner_desc.usb_pd = false;
//		chip->partner_desc.accessory = TYPEC_ACCESSORY_NONE;
		chip->partner = typec_register_partner(chip->typec_port, &chip->partner_desc);
	}
}



/*********************************************************************************************************************/
/*********************************************************************************************************************/
/******************************************      IRQ/Threading Helpers       *****************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/
FSC_S32 fusb_EnableInterrupts(void)
{
    FSC_S32 ret = 0;
    struct fusb30x_chip* chip = fusb30x_GetChip();
    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
        return -ENOMEM;
    }

	wakeup_source_init(&chip->otg_wakelock, "otgwakelock");

    wakeup_source_init(&chip->fusb302_wakelock, "fusb302wakelock");
	wakeup_source_init(&chip->irq_wake_lock, "fusb302_irq_wakelock");
    /* Set up IRQ for INT_N GPIO */
    ret = gpio_to_irq(chip->gpio_IntN); // Returns negative errno on error
    if (ret < 0)
    {
        FUSB_LOG("Error: Unable to request IRQ for INT_N GPIO! Error code: %d\n", ret);
        chip->gpio_IntN_irq = -1;   // Set to indicate error
        fusb_GPIO_Cleanup();
        return ret;
    }
    chip->gpio_IntN_irq = ret;
    FUSB_LOG("Success: Requested INT_N IRQ: '%d'\n", chip->gpio_IntN_irq);

    /* Use NULL thread_fn as we will be queueing a work function in the handler.
     * Trigger is active-low, don't handle concurrent interrupts.
     * devm_* allocation/free handled by system
     */
    ret = devm_request_threaded_irq(&chip->client->dev, chip->gpio_IntN_irq,
        _fusb_isr_intn, NULL, IRQF_ONESHOT | IRQF_TRIGGER_FALLING | IRQF_NO_SUSPEND | IRQF_NO_THREAD,
        FUSB_DT_INTERRUPT_INTN, chip);

    if (ret)
    {
        FUSB_LOG("Error: Unable to request threaded IRQ for INT_N GPIO! Error code: %d\n", ret);
        fusb_GPIO_Cleanup();
        return ret;
    }

    enable_irq_wake(chip->gpio_IntN_irq);

    return 0;
}

void fusb_StartTimer(struct hrtimer *timer, FSC_U32 time_us)
{
    ktime_t ktime;
    struct fusb30x_chip *chip = fusb30x_GetChip();
    if (!chip) {
        FUSB_LOG("Chip structure is NULL!\n");
        return;
    }

    /* Set time in (seconds, nanoseconds) */
    ktime = ktime_set(0, time_us * 1000);
    hrtimer_start(timer, ktime, HRTIMER_MODE_REL);

    return;
}

void fusb_StopTimer(struct hrtimer *timer)
{
    struct fusb30x_chip *chip = fusb30x_GetChip();
    if (!chip) {
        FUSB_LOG("Chip structure is NULL!\n");
        return;
    }

    hrtimer_cancel(timer);

    return;
}

FSC_U32 get_system_time_us(void)
{
    unsigned long us;
    us = jiffies * 1000*1000 / HZ;
    return (FSC_U32)us;
}
#ifndef USE_QUEUE_WORK
static void fusb302_irq_work_handler(struct kthread_work *work)
{
   FSC_U32 timeout = 0;

    struct fusb30x_chip* chip =
        container_of(work, struct fusb30x_chip, irq_work);

    if (!chip)
    {
        pr_err("FUSB  %s - Chip structure is NULL!\n", __func__);
        return;
    }

    /* Disable timer while processing */
    fusb_StopTimer(&chip->sm_timer);
	if (!chip->fusb302_wakelock.active)
        __pm_stay_awake(&chip->fusb302_wakelock);
    down(&chip->suspend_lock);

    /* Run the state machine */
    core_state_machine(&chip->port);

    /* Double check the interrupt line before exiting */
    if (platform_get_device_irq_state(chip->port.PortID))
    {
    	kthread_queue_work(&chip->irq_worker, &chip->irq_work);
    }
    else
    {
        chip->queued = FALSE;

        /* Scan through the timers to see if we need a timer callback */
        timeout = core_get_next_timeout(&chip->port);

        if (timeout > 0)
        {
            if (timeout == 1)
            {
                /* A value of 1 indicates that a timer has expired
                 * or is about to expire and needs further processing.
                 */
            	kthread_queue_work(&chip->irq_worker, &chip->irq_work);
            }
            else
            {
                /* A non-zero time requires a future timer interrupt */
                fusb_StartTimer(&chip->sm_timer, timeout);
            }
        }
    }

    up(&chip->suspend_lock);
    __pm_relax(&chip->fusb302_wakelock);
}
#endif

/*******************************************************************************
* Function:        _fusb_isr_intn
* Input:           irq - IRQ that was triggered
*                  dev_id - Ptr to driver data structure
* Return:          irqreturn_t - IRQ_HANDLED on success, IRQ_NONE on failure
* Description:     Activates the core
********************************************************************************/
static irqreturn_t _fusb_isr_intn(FSC_S32 irq, void *dev_id)
{
    struct fusb30x_chip* chip = dev_id;
	__pm_wakeup_event(&chip->irq_wake_lock, 500);

    if (!chip)
    {
        FUSB_LOG("Error: Chip structure is NULL!\n");
        return IRQ_NONE;
    }

    fusb_StopTimer(&chip->sm_timer);
#ifdef USE_QUEUE_WORK
    /* Schedule the process to handle the state machine processing */
    if (!chip->queued)
    {
      chip->queued = TRUE;
      queue_work(chip->highpri_wq, &chip->sm_worker);
    }
#else
    if (!chip->queued)
    {
      	chip->queued = TRUE;
      	kthread_queue_work(&chip->irq_worker, &chip->irq_work);
    }
#endif
    return IRQ_HANDLED;
}

static enum hrtimer_restart fusb_sm_timer_callback(struct hrtimer *timer)
{
    struct fusb30x_chip* chip =
        container_of(timer, struct fusb30x_chip, sm_timer);

    if (!chip)
    {
        FUSB_LOG("Chip structure is NULL!\n");
        return HRTIMER_NORESTART;
    }
#ifdef USE_QUEUE_WORK
    /* Schedule the process to handle the state machine processing */
    if (!chip->queued)
    {
        chip->queued = TRUE;
        queue_work(chip->highpri_wq, &chip->sm_worker);
    }
#else
    if (!chip->queued)
    {
		chip->queued = TRUE;
		kthread_queue_work(&chip->irq_worker, &chip->irq_work);
	}
#endif
    return HRTIMER_NORESTART;
}

#ifdef USE_QUEUE_WORK
static void work_function(struct work_struct *work)
{
    FSC_U32 timeout = 0;

    struct fusb30x_chip* chip =
        container_of(work, struct fusb30x_chip, sm_worker);

    if (!chip)
    {
        FUSB_LOG("Chip structure is NULL!\n");
        return;
    }

    /* Disable timer while processing */
    fusb_StopTimer(&chip->sm_timer);

    __pm_stay_awake(&chip->fusb302_wakelock);
    down(&chip->suspend_lock);

    /* Run the state machine */
    core_state_machine(&chip->port);

    /* Double check the interrupt line before exiting */
    if (platform_get_device_irq_state(chip->port.PortID))
    {
        queue_work(chip->highpri_wq, &chip->sm_worker);
    }
    else
    {
        chip->queued = FALSE;

        /* Scan through the timers to see if we need a timer callback */
        timeout = core_get_next_timeout(&chip->port);

        if (timeout > 0)
        {
            if (timeout == 1)
            {
                /* A value of 1 indicates that a timer has expired
                 * or is about to expire and needs further processing.
                 */
                queue_work(chip->highpri_wq, &chip->sm_worker);
            }
            else
            {
                /* A non-zero time requires a future timer interrupt */
                fusb_StartTimer(&chip->sm_timer, timeout);
            }
        }
    }

    up(&chip->suspend_lock);
    __pm_relax(&chip->fusb302_wakelock);
}
#endif
/* add for platform system interface */

#if 1

void fusb_force_source(struct dual_role_phy_instance *dual_role)
{
	struct fusb30x_chip* chip = fusb30x_GetChip();
	FUSB_LOG("\n");
	core_set_source(&chip->port);

	if (dual_role)
		dual_role_instance_changed(dual_role);
}
void fusb_force_sink(struct dual_role_phy_instance *dual_role)
{
	struct fusb30x_chip* chip = fusb30x_GetChip();
	FUSB_LOG("\n");
	core_set_sink(&chip->port);
	if (dual_role)
		dual_role_instance_changed(dual_role);
}
unsigned int fusb_get_dual_role_mode(void)
{
	struct fusb30x_chip* chip = fusb30x_GetChip();
	int mode = DUAL_ROLE_PROP_MODE_NONE;

	if (chip->port.CCPin != CCNone) {
		if (chip->port.sourceOrSink == SOURCE) {
			mode = DUAL_ROLE_PROP_MODE_DFP;
			FUSB_LOG("DUAL_ROLE_PROP_MODE_DFP, mode = %d\n",mode);
		} else {
			mode = DUAL_ROLE_PROP_MODE_UFP;
			FUSB_LOG("DUAL_ROLE_PROP_MODE_UFP, mode = %d\n",mode);
		}
	}
	FUSB_LOG("mode = %d\n", mode);
	return mode;
}
unsigned int fusb_get_dual_role_power(void)
{
	struct fusb30x_chip* chip = fusb30x_GetChip();
	int current_pr = DUAL_ROLE_PROP_PR_NONE;

	if (chip->port.CCPin != CCNone) {
		if (chip->port.sourceOrSink == SOURCE) {
			current_pr = DUAL_ROLE_PROP_PR_SRC;
			FUSB_LOG("DUAL_ROLE_PROP_PR_SRC, current_pr = %d\n",current_pr);
		} else {
			current_pr = DUAL_ROLE_PROP_PR_SNK;
			FUSB_LOG("DUAL_ROLE_PROP_PR_SNK, current_pr = %d\n",current_pr);
		}
	}
	return current_pr;
}
unsigned int fusb_get_dual_role_data(void)
{
	struct fusb30x_chip* chip = fusb30x_GetChip();
	int current_dr = DUAL_ROLE_PROP_DR_NONE;

	if (chip->port.CCPin != CCNone) {
		if (chip->port.PolicyIsDFP) {
			current_dr = DUAL_ROLE_PROP_DR_HOST;
			FUSB_LOG("DUAL_ROLE_PROP_DR_HOST, current_dr = %d\n",current_dr);
		} else {
			current_dr = DUAL_ROLE_PROP_DR_DEVICE;
			FUSB_LOG("DUAL_ROLE_PROP_DR_DEVICE, current_dr = %d\n",current_dr);
		}
	}
	FUSB_LOG("current_dr = %d\n", current_dr);
	return current_dr;
}
int dual_role_get_local_prop(struct dual_role_phy_instance *dual_role,
		enum dual_role_property prop, unsigned int *val)
{
	unsigned int mode = DUAL_ROLE_PROP_MODE_NONE;
	switch (prop) {
	case DUAL_ROLE_PROP_MODE:
		mode = fusb_get_dual_role_mode();
		*val = mode;
		break;
	case DUAL_ROLE_PROP_PR:
		mode = fusb_get_dual_role_power();
		*val = mode;
		break;
	case DUAL_ROLE_PROP_DR:
		mode = fusb_get_dual_role_data();
		*val = mode;
		break;
	default:
		return -ENODATA;
	}
	return 0;
}
int dual_role_set_prop(struct dual_role_phy_instance *dual_role,
		enum dual_role_property prop, const unsigned int *val)
{
	struct fusb30x_chip* chip = fusb30x_GetChip();
	unsigned int mode = fusb_get_dual_role_mode();

	if (!chip) {
		FUSB_LOG("Error: Chip structure is NULL!\n");
		return -1;
	}
	FUSB_LOG("prop=%d,val=%d,mode=%d\n",prop, *val, mode);
	switch (prop) {
	case DUAL_ROLE_PROP_MODE:
		if (*val != mode) {
			if (mode == DUAL_ROLE_PROP_MODE_UFP)
				fusb_force_source(dual_role);
			else if (mode == DUAL_ROLE_PROP_MODE_DFP)
				fusb_force_sink(dual_role);
		}
		break;
	case DUAL_ROLE_PROP_PR:
		FUSB_LOG("DUAL_ROLE_PROP_PR\n");
		break;
	case DUAL_ROLE_PROP_DR:
		FUSB_LOG("DUAL_ROLE_PROP_DR\n");
		break;
	default:
		FUSB_LOG("default case\n");
		break;
	}
	return 0;
}
int dual_role_is_writeable(struct dual_role_phy_instance *dual_role,
		enum dual_role_property prop)
{
	switch (prop) {
	case DUAL_ROLE_PROP_MODE:
		return 1;
		break;
	case DUAL_ROLE_PROP_DR:
	case DUAL_ROLE_PROP_PR:
		return 0;
		break;
	default:
		break;
	}
	return 1;
}
#endif

void stop_usb_host(struct fusb30x_chip* chip)
{

	if(chip->extcon == NULL)
	    return;

	// FUSB_LOG("\n");
	extcon_set_state_sync(chip->extcon, EXTCON_USB_HOST, 0);
}

void start_usb_host(struct fusb30x_chip* chip, bool ss)
{
	union extcon_property_value val;

	// FUSB_LOG("ss=%d\n", ss);

	if(chip->extcon == NULL)
	    return;


	val.intval = (chip->port.CCPin == CC2);
	extcon_set_property(chip->extcon, EXTCON_USB_HOST,
			EXTCON_PROP_USB_TYPEC_POLARITY, val);

	val.intval = ss;
	extcon_set_property(chip->extcon, EXTCON_USB_HOST,
			EXTCON_PROP_USB_SS, val);

	extcon_set_state_sync(chip->extcon, EXTCON_USB_HOST, 1);
}

void stop_usb_peripheral(struct fusb30x_chip* chip)
{

	if(chip->extcon == NULL)
	    return;

	// FUSB_LOG("\n");
	extcon_set_state_sync(chip->extcon, EXTCON_USB, 0);
}

void start_usb_peripheral(struct fusb30x_chip* chip)
{
	union extcon_property_value val;

	if(chip->extcon == NULL)
	    return;


	val.intval = (chip->port.CCPin == CC2);
	extcon_set_property(chip->extcon, EXTCON_USB,
			EXTCON_PROP_USB_TYPEC_POLARITY, val);

	val.intval = 1;
	extcon_set_property(chip->extcon, EXTCON_USB, EXTCON_PROP_USB_SS, val);

	val.intval = chip->port.SinkCurrent > utccDefault ? 1 : 0;
#if (LINUX_VERSION_CODE < KERNEL_VERSION(5, 4, 0))
	extcon_set_property_capability(chip->extcon, EXTCON_USB,
				       EXTCON_PROP_USB_TYPEC_MED_HIGH_CURRENT);
#endif /* (LINUX_VERSION_CODE < KERNEL_VERSION(5, 4, 0)) */

	extcon_set_state_sync(chip->extcon, EXTCON_USB, 1);
}

void set_otg_regulator(struct fusb30x_chip* chip,bool enabled)
{
    struct regulator *otg_reg = devm_regulator_get(&chip->client->dev, "usb-otg-vbus");
    if(!otg_reg){
		FUSB_LOG("otg_reg == NULL\n");
        return;
	}


	if(!regulator_is_enabled(otg_reg) && enabled) {
		regulator_enable(otg_reg);

        if (!chip->otg_wakelock.active) {
            __pm_stay_awake(&chip->otg_wakelock);
        }

	}else if(regulator_is_enabled(otg_reg) && !enabled) {
		regulator_disable(otg_reg);

        if (chip->otg_wakelock.active) {
            __pm_relax(&chip->otg_wakelock);
        }

	}

}
EXPORT_SYMBOL(set_otg_regulator);

void handle_core_event(FSC_U32 event, FSC_U8 portId,
		void *usr_ctx, void *app_ctx)
{
    // union power_supply_propval val = {0};
//	static int usb_state = 0;
	static bool start_power_swap = FALSE;
	FSC_U32 set_voltage;
	FSC_U32 op_current;
	struct fusb30x_chip* chip = fusb30x_GetChip();

	if (!chip) {
		FUSB_LOG("Error: Chip structure is NULL!\n");
		return;
	}
	switch (event) {
	case CC1_ORIENT:
	case CC2_ORIENT:
		if (chip->during_port_type_swap) {
			chip->during_port_type_swap = FALSE;
			chip->port.PortConfig = chip->bak_port_config;
		}
		if (chip->port.ConnState == AudioAccessory) {
			chip->partner_desc.accessory = TYPEC_ACCESSORY_AUDIO;
		} else {
			chip->partner_desc.accessory = TYPEC_ACCESSORY_NONE;
        }
        if (chip->port.sourceOrSink == SINK) {

            cancel_delayed_work_sync(&chip->apsd_recheck_work);
            schedule_delayed_work(&chip->apsd_recheck_work, 300);


            typec_set_data_role(chip->typec_port, TYPEC_DEVICE);
            typec_set_pwr_role(chip->typec_port, TYPEC_SINK);
            if(chip->port.SinkCurrent < utccDefault)
                chip->port.SinkCurrent = utccDefault;
            else if(chip->port.SinkCurrent > utccInvalid)
                chip->port.SinkCurrent = utccInvalid;
            typec_set_pwr_opmode(chip->typec_port, chip->port.SinkCurrent - utccDefault);
            typec_set_vconn_role(chip->typec_port, TYPEC_SINK);
			typec_set_orientation(chip->typec_port, 
					(chip->port.CCPin==CC1)?TYPEC_ORIENTATION_NORMAL:TYPEC_ORIENTATION_REVERSE);
            fusb_register_partner(chip);

            chip->usb_state = 1;
            // dock_disable(); //zjb
        } else if (chip->port.sourceOrSink == SOURCE) {
            start_usb_host(chip, true);

            typec_set_data_role(chip->typec_port, TYPEC_HOST);
            typec_set_pwr_role(chip->typec_port, TYPEC_SOURCE);
            if(chip->port.SinkCurrent < utccDefault)
                chip->port.SinkCurrent = utccDefault;
            else if(chip->port.SinkCurrent > utccInvalid)
                chip->port.SinkCurrent = utccInvalid;
            typec_set_pwr_opmode(chip->typec_port, chip->port.SourceCurrent - utccDefault);
			typec_set_vconn_role(chip->typec_port, TYPEC_SOURCE);
			typec_set_orientation(chip->typec_port, 
				(chip->port.CCPin==CC1)?TYPEC_ORIENTATION_NORMAL:TYPEC_ORIENTATION_REVERSE);
            fusb_register_partner(chip);

            //dock_operate(); //zjb
            //usb_state = 2;
            chip->usb_state = 2;
            FUSB_LOG("start_usb_host\n");
        }

        if(chip->charger_extcon.mmi_chg != NULL) {

            chip->charger_extcon.mmi_chg->typec_cc_orientation = chip->port.CCPin;
            if(chip->port.CCPin == 2)
                chip->charger_extcon.mmi_chg->typec_cc_orientation = 0;

            FUSB_LOG("g_cc_polarity[%d]\n", chip->charger_extcon.mmi_chg->typec_cc_orientation);
        }

        if (!chip->fusb302_wakelock.active)
            __pm_stay_awake(&chip->fusb302_wakelock);
        break;
	case CC_NO_ORIENT:
		typec_set_pwr_opmode(chip->typec_port, TYPEC_PWR_MODE_USB);
		FUSB_LOG("CC_NO_ORIENT=0x%x\n", event);

		cancel_delayed_work_sync(&chip->apsd_recheck_work);

		start_power_swap = false;
		if (chip->usb_state == 1) {
			stop_usb_peripheral(chip);
			chip->usb_state = 0;
			FUSB_LOG("stop_usb_peripheral,event=0x%x,chip->usb_state=%d\n",
				event, chip->usb_state);
			// dock_operate(); //zjb
		} else if ( chip->usb_state== 2) {
			stop_usb_host(chip);
			chip->usb_state = 0;
			FUSB_LOG("stop_usb_host,event=0x%x,chip->usb_state=%d\n",
				event, chip->usb_state);
		}
        chip->during_drpr_swap = FALSE;
#if 0
		val.intval = POWER_SUPPLY_PD_INACTIVE;
		power_supply_set_property(chip->usb_psy,
			POWER_SUPPLY_PROP_PD_ACTIVE, &val);

		val.intval = 0;
		power_supply_set_property(chip->usb_psy,
			POWER_SUPPLY_PROP_PD_CURRENT_MAX, &val);

		val.intval = 5000000;
		power_supply_set_property(chip->usb_psy,
			POWER_SUPPLY_PROP_PD_VOLTAGE_MIN, &val);
		power_supply_set_property(chip->usb_psy,
			POWER_SUPPLY_PROP_PD_VOLTAGE_MAX, &val);
#endif

		dual_role_instance_changed(chip->dual_role);

        if(chip->charger_extcon.mmi_chg != NULL){

            chip->charger_extcon.mmi_chg->typec_cc_orientation = 2;
            chip->charger_extcon.mmi_chg->is_pd_status = false;
            mmi_charger_update_charging_status();
            chip->charger_extcon.mmi_chg->can_set_pdcharger_one_time = true;
            mmi_discharger_and_notcharging(SLAVE_CHARGER_CONTROL, true);
            FUSB_LOG("g_cc_polarity[%d]\n", chip->charger_extcon.mmi_chg->typec_cc_orientation);
        }

        if (chip->partner) {
            typec_unregister_partner(chip->partner);
            chip->partner = NULL;
        }

        if (chip->fusb302_wakelock.active)
		    __pm_relax(&chip->fusb302_wakelock);

		break;
	case PD_STATE_CHANGED:
		// FUSB_LOG("PD_STATE_CHANGED=0x%x, PE_ST=%d\n",event, chip->port.PolicyState);
        if (chip->port.PolicyState == peSinkReady ||
			chip->port.PolicyState == peSourceReady)
			typec_set_pwr_opmode(chip->typec_port, TYPEC_PWR_MODE_PD);

		if (chip->port.PolicyState == peSinkReady &&
			chip->port.PolicyHasContract == TRUE) {
#if 0
			val.intval = POWER_SUPPLY_PD_ACTIVE;
			power_supply_set_property(chip->usb_psy,POWER_SUPPLY_PROP_PD_ACTIVE, &val);

			FUSB_LOG("req_obj=0x%x, sel_src_caps=0x%x\n",
				chip->port.USBPDContract.object,
				chip->port.SrcCapsReceived[
				chip->port.USBPDContract.FVRDO.ObjectPosition - 1].object);
#endif
			set_voltage = chip->port.SrcCapsReceived[
				chip->port.USBPDContract.FVRDO.ObjectPosition - 1].FPDOSupply.Voltage;
			op_current = chip->port.SinkRequest.FVRDO.OpCurrent;

			FUSB_LOG("set_voltage=%d, op_current=%d\n", set_voltage, op_current);

        #if 0
			set_voltage = chip->port.SrcCapsReceived[
				chip->port.USBPDContract.FVRDO.ObjectPosition].FPDOSupply.Voltage;
			op_current =chip->port.SrcCapsReceived[
				chip->port.USBPDContract.FVRDO.ObjectPosition].FPDOSupply.MaxCurrent;
			FUSB_LOG("set_voltage=%d, op_current=%d\n", set_voltage, op_current);
			if (op_current > 0){
				val.intval = op_current * 10 * 1000;
				power_supply_set_property(chip->usb_psy,
					POWER_SUPPLY_PROP_PD_CURRENT_MAX, &val);
				power_supply_set_property(chip->usb_psy,
					POWER_SUPPLY_PROP_PD_VOLTAGE_MIN, &val);
				if (set_voltage > 100){
					val.intval = 9000000;
					power_supply_set_property(chip->usb_psy,
						POWER_SUPPLY_PROP_PD_VOLTAGE_MAX, &val);
				} else {
					val.intval = 5000000;
					power_supply_set_property(chip->usb_psy,
						POWER_SUPPLY_PROP_PD_VOLTAGE_MAX, &val);
				}
			}
        #endif

            if(chip->charger_extcon.mmi_chg != NULL){
                chip->charger_extcon.mmi_chg->is_pd_status = true;
                mmi_setup_pd_charger_up_input_voltage_current();
            }

        }
		break;
	case PD_NO_CONTRACT:
#if 0
		val.intval = POWER_SUPPLY_PD_INACTIVE;
		power_supply_set_property(chip->usb_psy,
			POWER_SUPPLY_PROP_PD_ACTIVE, &val);

		val.intval = 5000000;
		power_supply_set_property(chip->usb_psy,
			POWER_SUPPLY_PROP_PD_VOLTAGE_MIN, &val);
		power_supply_set_property(chip->usb_psy,
			POWER_SUPPLY_PROP_PD_VOLTAGE_MAX, &val);
#endif
		break;
#if 0
	case SVID_EVENT:
		break;
	case DP_EVENT:
		FUSB_LOG("DP_EVENT=0x%x\n", event);
		FUSB_LOG("chip->port.AutoVdmState=%d\n",
			chip->port.AutoVdmState);
		break;
#endif
	case DATA_ROLE:
        pr_err("FUSB - %s:DATA_ROLE=%d", __func__, chip->port.PolicyIsDFP);
		if (chip->port.PolicyIsDFP == FALSE) {
			stop_usb_host(chip);
			start_usb_peripheral(chip);
			chip->usb_state = 1;
            typec_set_data_role(chip->typec_port, TYPEC_DEVICE);
		} else if (chip->port.PolicyIsDFP == TRUE) {
			stop_usb_peripheral(chip);
			start_usb_host(chip, true);
			chip->usb_state = 2;
            typec_set_data_role(chip->typec_port, TYPEC_HOST);
		}
        chip->during_drpr_swap = FALSE;

		break;
	case POWER_ROLE:
		pr_err("FUSB - %s:POWER_ROLE=0x%x", __func__, event);
		if (chip->port.PolicyIsSource) {
			typec_set_pwr_role(chip->typec_port, TYPEC_SOURCE);
			typec_set_pwr_opmode(chip->typec_port, chip->port.SourceCurrent - utccDefault);
		} else {
			typec_set_pwr_role(chip->typec_port, TYPEC_SINK);
			typec_set_pwr_opmode(chip->typec_port, chip->port.SourceCurrent - utccDefault);
		}
		chip->during_drpr_swap = FALSE;
		if (start_power_swap == FALSE) {
			start_power_swap = true;
//			val.intval = 1;
//			power_supply_set_property(chip->usb_psy,
//			 	POWER_SUPPLY_PROP_PR_SWAP, &val);
//
		} else {
			start_power_swap = false;
//			val.intval = 0;
//			power_supply_set_property(chip->usb_psy,
//				POWER_SUPPLY_PROP_PR_SWAP, &val);
		}
        mdelay(10);

		break;
    case PD_NEW_CONTRACT:
        // pr_info("FUSB302B : - PD_NEW_CONTRACT\n");
        if (chip->port.PolicyIsDFP && chip->usb_state != 2) {
            stop_usb_peripheral(chip);
            start_usb_host(chip, true);
            chip->usb_state = 2;
            typec_set_data_role(chip->typec_port, TYPEC_HOST);
        } else if (!chip->port.PolicyIsDFP && chip->usb_state != 1) {
            stop_usb_host(chip);
            start_usb_peripheral(chip);
            chip->usb_state = 1;
            typec_set_data_role(chip->typec_port, TYPEC_DEVICE);
        }
        chip->during_drpr_swap = FALSE;
        break;
#if 0
    case HARD_RESET:
        pr_err("FUSB302B : - HARD_RESET\n");
        if (chip->port.PolicyIsSource) {
            stop_usb_peripheral(chip);
            start_usb_host(chip, true);
            chip->usb_state = 2;
            typec_set_data_role(chip->typec_port, TYPEC_HOST);
        } else {
            stop_usb_host(chip);
            start_usb_peripheral(chip);
            chip->usb_state = 1;
            typec_set_data_role(chip->typec_port, TYPEC_DEVICE);
        }
        chip->during_drpr_swap = FALSE;
    break;
#endif
	default:
		FUSB_LOG("default=0x%x", event);
		break;
	}
}


static void fusb_apsd_recheck_work(struct work_struct *work)
{
    struct fusb30x_chip *chip = container_of(work, struct fusb30x_chip,
            apsd_recheck_work.work);
    union power_supply_propval val = {.intval = 0};
    static u8 check_cnt = 0;
    int ret = 0;

    if ((chip->port.sourceOrSink == SINK) && (chip->port.CCPin != CCNone)) {
        ret = power_supply_get_property(chip->usb_psy,POWER_SUPPLY_PROP_TX_ADAPTER, &val);
        if(ret < 0  ||  val.intval == POWER_SUPPLY_TYPE_UNKNOWN) {
            if (check_cnt <= 5) {
                schedule_delayed_work(&chip->apsd_recheck_work, msecs_to_jiffies(200));
                check_cnt++;
            }
            return;
        } else {
            if (val.intval == POWER_SUPPLY_TYPE_USB ||
                val.intval == POWER_SUPPLY_TYPE_USB_CDP ||
                val.intval == POWER_SUPPLY_TYPE_USB_FLOAT ||
                val.intval == POWER_SUPPLY_TYPE_USB_PD) {
                start_usb_peripheral(chip);
                chip->usb_state = 1;
            }
        }
    }
    check_cnt = 0;
}


void fusb_init_event_handler(void)
{

	struct fusb30x_chip* chip = fusb30x_GetChip();
	INIT_DELAYED_WORK(&chip->apsd_recheck_work, fusb_apsd_recheck_work);

	register_observer(CC_ORIENT_ALL|PD_CONTRACT_ALL|POWER_ROLE|
			PD_STATE_CHANGED|DATA_ROLE|EVENT_ALL,
			handle_core_event, NULL);
}

