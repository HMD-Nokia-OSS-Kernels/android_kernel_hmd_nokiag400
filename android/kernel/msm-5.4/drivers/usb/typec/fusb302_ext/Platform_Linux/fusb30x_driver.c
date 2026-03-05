/*
 * File:   fusb30x_driver.c
 * Company: Fairchild Semiconductor
 *
 * Created on September 2, 2015, 10:22 AM
 */
/* Standard Linux includes */
#include <linux/init.h>                                                         // __init, __initdata, etc
#include <linux/module.h>                                                       // Needed to be a module
#include <linux/kernel.h>                                                       // Needed to be a kernel module
#include <linux/i2c.h>                                                          // I2C functionality
#include <linux/slab.h>                                                         // devm_kzalloc
#include <linux/types.h>                                                        // Kernel datatypes
#include <linux/errno.h>                                                        // EINVAL, ERANGE, etc
#include <linux/of_device.h>                                                    // Device tree functionality
#include <linux/extcon.h>
#include <linux/extcon-provider.h>
#include <linux/regulator/consumer.h>
#include <linux/power_supply.h>
/* Driver-specific includes */
#include "fusb30x_global.h"                                                     // Driver-specific structures/types
#include "platform_helpers.h"                                                   // I2C R/W, GPIO, misc, etc
#include "../core/core.h"                                                       // GetDeviceTypeCStatus
#include "../core/TypeC.h"
#include "class-dual-role.h"
#ifdef FSC_DEBUG
#include "dfs.h"
#endif // FSC_DEBUG
#include "fusb30x_driver.h"
#include <linux/delay.h>
#include <linux/extcon.h>
#include <linux/version.h>

extern int typec_mode;
extern int typec_rotation;
extern int mmi_charger_set_pd_power_cap(int select_ua, int select_uv);

#define FUSB302B_ENABLE_LOG 1
#define FUSB_LOG(fmt, arg...)                                                 \
	{                                                                          \
		if (FUSB302B_ENABLE_LOG)                                                   \
			pr_err("FUSB302B : %s-%d : " fmt, __FUNCTION__ ,__LINE__,##arg);  \
		else {}                                                                \
	}
/******************************************************************************
* Driver functions
******************************************************************************/
static int __init fusb30x_init(void)
{
	FUSB_LOG("Start driver initialization...\n");

	return i2c_add_driver(&fusb30x_driver);
}

static void __exit fusb30x_exit(void)
{
	i2c_del_driver(&fusb30x_driver);
	FUSB_LOG("Driver deleted...\n");
}

static int fusb302_i2c_resume(struct device* dev)
{
    struct fusb30x_chip *chip;
        struct i2c_client *client = to_i2c_client(dev);

        if (client) {
            chip = i2c_get_clientdata(client);
                if (chip)
                up(&chip->suspend_lock);
        }
     return 0;
}

static int fusb302_i2c_suspend(struct device* dev)
{
    struct fusb30x_chip* chip;
        struct i2c_client* client =  to_i2c_client(dev);

        if (client) {
             chip = i2c_get_clientdata(client);
                 if (chip)
                    down(&chip->suspend_lock);
        }
        return 0;
}

enum dual_role_property fusb_drp_properties[] = {
	DUAL_ROLE_PROP_SUPPORTED_MODES,
	DUAL_ROLE_PROP_MODE,
	DUAL_ROLE_PROP_PR,
	DUAL_ROLE_PROP_DR,
};
static const unsigned int usbpd_extcon_cable[] = {
	EXTCON_USB,
	EXTCON_USB_HOST,
	EXTCON_DISP_DP,
	EXTCON_NONE,
};

#if 0
bool is_poweroff_charge()
{
	char *ptr;
	FUSB_LOG("=====================saved_command_line=(%s)\n", saved_command_line);
	ptr = strstr(saved_command_line, "androidboot.mode=charger");
	if (ptr != NULL)
	{
		FUSB_LOG("==========power_off_charge=======true====\r\n");
		return true;
	}
		FUSB_LOG("==========power_off_charge=====false======\r\n");
	return false;
}
#endif


struct tcpm_power_cap_val {
	uint8_t type;
	uint8_t apdo_type;
	uint8_t pwr_limit;
	
	int max_mv;
	int min_mv;
	union{
		int uw;
		int ma;
	};
};


struct tcpm_power_cap_list {
	uint8_t nr;
	struct tcpm_power_cap_val cap_val[7];
};

struct tcpm_remote_power_cap {
	 uint8_t selected_cap_idx;
     uint8_t nr;
	 int max_mv[7];
	 int min_mv[7];
	 int min_ma[7];
	 uint8_t type[7];
};

int usbpd_send_request(u8 reqPos)
{
    struct Port* port;
    struct fusb30x_chip* chip = fusb30x_GetChip();

    FUSB_LOG("FUSB enter: %s, reqPos=%8x\n", __func__, reqPos);
    if (!chip || !chip->port.PolicyHasContract) {
        FUSB_LOG("FUSB:%s No PDPHY or PD isn't supported\n");
        return -1;
    }
    port = &chip->port;

    port->PolicyMsgTxSop = SOP_TYPE_SOP;

    port->PDTransmitHeader.word = 0;
    port->PDTransmitHeader.MessageType = DMTRequest;
    port->PDTransmitHeader.NumDataObjects = 1;
    port->PDTransmitHeader.PortDataRole = port->PolicyIsDFP;
    port->PDTransmitHeader.PortPowerRole = port->PolicyIsSource;
    port->PDTransmitHeader.SpecRevision = DPM_SpecRev(port, SOP_TYPE_SOP);

    port->PDTransmitObjects[0].object = 0;
    port->PDTransmitObjects[0].FVRDO.ObjectPosition = reqPos & 0x07;
    port->PDTransmitObjects[0].FVRDO.GiveBack = port->PortConfig.SinkGotoMinCompatible;
    port->PDTransmitObjects[0].FVRDO.NoUSBSuspend = port->PortConfig.SinkUSBSuspendOperation;
    port->PDTransmitObjects[0].FVRDO.USBCommCapable = port->PortConfig.SinkUSBCommCapable;

    port->PDTransmitObjects[0].FVRDO.OpCurrent = 
        port->SrcCapsReceived[reqPos-1].FPDOSupply.MaxCurrent;
    port->PDTransmitObjects[0].FVRDO.MinMaxCurrent = 
        port->SrcCapsReceived[reqPos-1].FPDOSupply.MaxCurrent;
    port->PDTransmitObjects[0].FVRDO.CapabilityMismatch = FALSE;

    port->USBPDTxFlag = TRUE;
#ifdef USE_QUEUE_WORK
    if (!chip->queued)
    {
        FUSB_LOG("FUSB queued\n");
        chip->queued = TRUE;
        queue_work(chip->highpri_wq, &chip->sm_worker);
    }
#else
    if (!chip->queued)
    {
        FUSB_LOG("FUSB queued\n");
        chip->queued = TRUE;
        kthread_queue_work(&chip->irq_worker, &chip->irq_work);
    }
#endif
	return 0;
}

int fusb302_set_remote_power_cap(int mv, int ma)
{
	int i = 0;
	struct fusb30x_chip* chip = fusb30x_GetChip();
	for (i = 0; i < chip->port.SrcCapsHeaderReceived.NumDataObjects; i++){
		if (chip->port.SrcCapsReceived[i].FPDOSupply.Voltage == mv ) {
			usbpd_send_request(i+1);
			return 0;
		}
	}
	return -1;
}

int fusb302_get_remote_power_cap(struct tcpm_remote_power_cap * remote_cap)
{
	int ret = -1;
	int i = 0;
	struct fusb30x_chip* chip = fusb30x_GetChip();
	struct Port* port = &chip->port;

	if (!remote_cap)
		return ret;

	remote_cap->nr = chip->port.SrcCapsHeaderReceived.NumDataObjects;
	remote_cap->selected_cap_idx = chip->port.USBPDContract.FVRDO.ObjectPosition;
	for (i = 0; i < remote_cap->nr; i++) {
		remote_cap->type[i] = port->SrcCapsReceived[i].PDO.SupplyType;
		if (remote_cap->type[i] == pdoTypeFixed) {
			remote_cap->min_mv[i] = remote_cap->max_mv[i] = port->SrcCapsReceived[i].FPDOSupply.Voltage;
			remote_cap->min_ma[i] = remote_cap->max_mv[i] = port->SrcCapsReceived[i].FPDOSupply.MaxCurrent;
		}
		else if (remote_cap->type[i] == pdoTypeAugmented) {
			remote_cap->min_mv[i] = port->SrcCapsReceived[i].PPSAPDO.MinVoltage;
			remote_cap->min_mv[i] = port->SrcCapsReceived[i].PPSAPDO.MaxVoltage;
			remote_cap->min_ma[i] = remote_cap->max_mv[i] = port->SrcCapsReceived[i].FPDOSupply.MaxCurrent;
		}
		else
			return ret;
	}
	return 0;
}

static int fusb302_get_pd_power_cap(struct tcpm_power_cap_list *cap_val_list)
{
	int i;
	struct tcpm_remote_power_cap remote_cap;
	remote_cap.nr = 0;
	remote_cap.selected_cap_idx = 0;
	fusb302_get_remote_power_cap(&remote_cap);
	if (remote_cap.nr != 0) {
		cap_val_list->nr = remote_cap.nr;
		for (i = 0; i < remote_cap.nr; i++) {
			cap_val_list->cap_val[i].min_mv = remote_cap.min_mv[i]/20*1000;
			cap_val_list->cap_val[i].max_mv = remote_cap.max_mv[i]*10;
			cap_val_list->cap_val[i].ma = remote_cap.min_ma[i]*10;
			cap_val_list->cap_val[i].type = remote_cap.type[i];
		}

		FUSB_LOG(" mv:[%d,%d] ma:%d type:%d mv:[%d,%d] ma:%d type:%d mv:[%d,%d] ma:%d type:%d mv:[%d,%d] ma:%d type:%d\n",
			remote_cap.min_mv[0],remote_cap.max_mv[0], remote_cap.min_ma[0],remote_cap.type[0],
			remote_cap.min_mv[1],remote_cap.max_mv[1], remote_cap.min_ma[1],remote_cap.type[1],
			remote_cap.min_mv[2],remote_cap.max_mv[2], remote_cap.min_ma[2],remote_cap.type[2],
			remote_cap.min_mv[3],remote_cap.max_mv[3], remote_cap.min_ma[3],remote_cap.type[3]);

		return remote_cap.nr;
	}
	return 0;
}

#define LINE_RESISTANCE_MOHM 250
static int fusb302_set_pd_power_cap(struct tcpm_power_cap_list cap_val_list, unsigned int mUI)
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
	ret |= fusb302_set_remote_power_cap(cap_val_list.cap_val[i].min_mv*20/1000, select_ma);
	FUSB_LOG("select mv: %d ,ma: %d \n",cap_val_list.cap_val[i].min_mv,cap_val_list.cap_val[i].ma);
	mmi_charger_set_pd_power_cap(select_ma, select_mv);
	// FUSB_LOG("cap_val_list.cap_val[i].min_mv = %d \n",cap_val_list.cap_val[i].min_mv*20/1000);


    if(!ret)
        return 0;

    return -1;
}

void fusb_set_pd_power_cap_work(unsigned int mUI)
{
    struct tcpm_power_cap_list remote_cap_list;
    fusb302_get_pd_power_cap(&remote_cap_list);
    fusb302_set_pd_power_cap(remote_cap_list, mUI);
}
#define FUSB302_PROBE_CNT_MAX 3
#define FUSB302_READ_ID_MAX 5

static int fusb_get_charger_extcon(struct fusb30x_chip* chip)
{
	int ret = 0;
	chip->charger_extcon.psy = power_supply_get_by_name("mmi-charger");
	if(!chip->charger_extcon.psy){
		ret = -EINVAL;
	}
	else{
		chip->charger_extcon.mmi_chg = power_supply_get_drvdata(chip->charger_extcon.psy);
		if(!chip->charger_extcon.mmi_chg){
			ret = -EINVAL;
		}
		chip->extcon = chip->charger_extcon.mmi_chg->extcon;
		chip->charger_extcon.mmi_chg->mmi_setup_charger_powercap_from_pd = fusb_set_pd_power_cap_work;
	}
	FUSB_LOG("extcon:%p\n",chip->extcon);
	return ret;
}

#define MODEL_NAME "FUSB302U\0"
static int fusb30x_probe(struct i2c_client* client,
                          const struct i2c_device_id* id)
{
	int ret = 0,i;
	struct fusb30x_chip* chip;
	struct i2c_adapter* adapter;
	struct power_supply *usb_psy;
	// struct power_supply *pogo_psy;
//#ifdef CONFIG_DUAL_ROLE_USB_INTF
	struct dual_role_phy_desc *dual_desc;
	struct dual_role_phy_instance *dual_role;
//#endif
	static int probe_cnt = 0;
	union power_supply_propval val = {.intval = 0};
	client->addr = 0x22;
	FUSB_LOG("probe_cnt = %d\n", ++probe_cnt);
	if (!client) {
		FUSB_LOG("Error: Client structure is NULL!\n");
		return -EINVAL;
	}

	/* Make sure probe was called on a compatible device */
	if (!of_match_device(fusb302_match_table, &client->dev)) {
		FUSB_LOG("Error: Device tree mismatch!\n");
		return -EINVAL;
	}
	FUSB_LOG("Device tree matched!\n");

	/* register power supply */
	usb_psy = power_supply_get_by_name("usb");
	if (!usb_psy) {
		FUSB_LOG("Could not get USB power_supply, deferring probe\n");
		return -EPROBE_DEFER;
	}

#if 0
	pogo_psy = power_supply_get_by_name("customer");
	if (!pogo_psy) {
		FUSB_LOG("Could not get USB power_supply, deferring probe\n",
			);
		return -EPROBE_DEFER;
	}
#endif

	/* Allocate space for our chip structure (devm_* is managed by the device) */
	chip = devm_kzalloc(&client->dev, sizeof(*chip), GFP_KERNEL);
	if (!chip) {
		FUSB_LOG("Error: Unable to allocate memory for g_chip!\n");

		power_supply_put(usb_psy);
		// power_supply_put(pogo_psy); //modfied by zjb
		if (probe_cnt >= FUSB302_PROBE_CNT_MAX)
			goto out;
		else
			return -EIO;
	}

	chip->client = client;// Assign our client handle to our chip
	fusb30x_SetChip(chip);// Set our global chip's address to the newly allocated memory
	FUSB_LOG("Chip structure is set! Chip: %p ... g_chip: %p\n", chip, fusb30x_GetChip());

	/* Verify that the system has our required I2C/SMBUS functionality (see <linux/i2c.h> for definitions) */
	adapter = to_i2c_adapter(client->dev.parent);
	if (i2c_check_functionality(adapter, FUSB30X_I2C_SMBUS_BLOCK_REQUIRED_FUNC))
	{
		chip->use_i2c_blocks = true;
	}
	else
	{
		// If the platform doesn't support block reads, try with block writes and single reads (works with eg. RPi)
		// NOTE: It is likely that this may result in non-standard behavior, but will often be 'close enough' to work for most things
		FUSB_LOG( "Warning: I2C/SMBus block read/write functionality not supported, checking single-read mode...\n");
		if (!i2c_check_functionality(adapter, FUSB30X_I2C_SMBUS_REQUIRED_FUNC))
		{
			FUSB_LOG( "Error: Required I2C/SMBus functionality not supported!\n");
			FUSB_LOG( "I2C Supported Functionality Mask: 0x%x\n", i2c_get_functionality(adapter));
			if (probe_cnt >= FUSB302_PROBE_CNT_MAX)
				goto out;
			else
				return -EIO;
		}
	}
	FUSB_LOG("I2C Functionality check passed! Block reads: %s\n", chip->use_i2c_blocks ? "YES" : "NO");

	/* Assign our struct as the client's driverdata */
	i2c_set_clientdata(client, chip);
	FUSB_LOG("I2C client data set!\n");

	/* Verify that our device exists and that it's what we expect */
	for(i = 0; i < FUSB302_READ_ID_MAX; i++)
	{
		FUSB_LOG("read id %d timers!\n",i);
		if (fusb_IsDeviceValid())
			break;
		else if(i == (FUSB302_READ_ID_MAX - 1))
			return -EIO;
	}
	FUSB_LOG("Device check passed!\n");



	ret = fusb_get_charger_extcon(chip);
	if(ret < 0)
	{
		FUSB_LOG("Could not get USB extcon, deferring probe\n");
		return -EPROBE_DEFER;
	}


	/* Initialize the chip lock */
	mutex_init(&chip->lock);

	/* Initialize the chip's data members */
	fusb_InitChipData();
	FUSB_LOG("Chip struct data initialized!\n");

//#ifdef CONFIG_DUAL_ROLE_USB_INTF
  //  if (IS_ENABLED(CONFIG_DUAL_ROLE_USB_INTF)) {
		dual_desc = devm_kzalloc(&client->dev, sizeof(struct dual_role_phy_desc),
					GFP_KERNEL);
		if (!dual_desc) {
			FUSB_LOG("unable to allocate dual role descriptor\n");
			if (probe_cnt >= FUSB302_PROBE_CNT_MAX)
				goto out;
			else
				return -EIO;
		}
		dual_desc->name = "otg_default";
		dual_desc->supported_modes = DUAL_ROLE_SUPPORTED_MODES_DFP_AND_UFP;
		dual_desc->get_property = dual_role_get_local_prop;
		dual_desc->set_property = dual_role_set_prop;
		dual_desc->properties = fusb_drp_properties;
		dual_desc->num_properties = ARRAY_SIZE(fusb_drp_properties);
		dual_desc->property_is_writeable = dual_role_is_writeable;
		dual_role = devm_dual_role_instance_register(&client->dev, dual_desc);
		dual_role->drv_data = client;
		chip->dual_role = dual_role;
		chip->dr_desc = dual_desc;
	//}
//#endif

	chip->is_vbus_present = FALSE;
	chip->usb_psy = usb_psy;
	// chip->pogo_psy = pogo_psy; //zjb
	fusb_init_event_handler();

	/* reset fusb302*/
	fusb_reset();

	/* Initialize semaphore*/
	sema_init(&chip->suspend_lock, 1);

	/* Initialize the platform's GPIO pins and IRQ */
	ret = fusb_InitializeGPIO();
	if (ret)
	{
		FUSB_LOG( "Error: Unable to initialize GPIO!\n");
		return ret;
	}
	FUSB_LOG("GPIO initialized!\n");

	/* Initialize sysfs file accessors */
	fusb_Sysfs_Init();
	FUSB_LOG("Sysfs nodes created!\n");

#ifdef FSC_DEBUG
	/* Initialize debugfs file accessors */
	fusb_DFS_Init();
	FUSB_LOG("DebugFS nodes created!\n");
#endif // FSC_DEBUG

	/* Enable interrupts after successful core/GPIO initialization */
	ret = fusb_EnableInterrupts();
	if (ret)
	{
		FUSB_LOG( "Error: Unable to enable interrupts! Error code: %d\n", ret);
		if (probe_cnt >= FUSB302_PROBE_CNT_MAX)
			goto out;
		else
			return -EIO;
	}

	/* Initialize the core and enable the state machine (NOTE: timer and GPIO must be initialized by now)
	*  Interrupt must be enabled before starting 302 initialization */
	fusb_InitializeCore();
	FUSB_LOG("Core is initialized!\n");

	val.strval = MODEL_NAME;
	ret = power_supply_set_property(usb_psy,
			POWER_SUPPLY_PROP_MODEL_NAME, &val);

	FUSB_LOG("FUSB30X Driver loaded successfully!\n");
	return ret;

out:
	FUSB_LOG("%s!!\n", ret == -EPROBE_DEFER ?
			    "Over probe cnt max" : "OK");
 	return 0;
}

static int fusb30x_remove(struct i2c_client* client)
{
	FUSB_LOG("Removing fusb30x device!\n");

#ifdef FSC_DEBUG
	/* Remove debugfs file accessors */
	fusb_DFS_Cleanup();
	FUSB_LOG("DebugFS nodes removed.\n");
#endif // FSC_DEBUG

	fusb_GPIO_Cleanup();
	FUSB_LOG("FUSB30x device removed from driver...\n");
	return 0;
}

static void fusb30x_shutdown(struct i2c_client *client)
{

	FSC_U8 reset = 0x01; /* regaddr is 0x01 */
	FSC_U8 length = 0x01; /* length is 0x01 */
	FSC_BOOL ret = 0;

	ret = fusb_I2C_WriteData((FSC_U8)regReset, length, &reset);
	if (ret != 0)
		FUSB_LOG("device Reset failed, ret = %d\n", ret);

#if 0
	FSC_U8 reset = 0x01; /* regaddr is 0x01 */
	FSC_U8 data = 0x40; /* data is 0x40 */
	FSC_U8 length = 0x01; /* length is 0x01 */
	FSC_BOOL ret = 0;
	struct fusb30x_chip *chip = fusb30x_GetChip();

	if (!chip) {
		FUSB_LOG("FUSB shutdown - Chip structure is NULL!\n");
		return;
	}

	core_enable_typec(&chip->port, false);
	ret = DeviceWrite(chip->port.I2cAddr, regControl3, length, &data);
	if (ret != 0)
		FUSB_LOG("send hardreset failed, ret = %d\n", ret);

	SetStateUnattached(&chip->port);
	/* Enable the pull-up on CC1 */
	chip->port.Registers.Switches.PU_EN1 = 1;
	/* Disable the pull-down on CC1 */
	chip->port.Registers.Switches.PDWN1 = 0;
	/* Enable the pull-up on CC2 */
	chip->port.Registers.Switches.PU_EN2 = 1;
	/* Disable the pull-down on CC2 */
	chip->port.Registers.Switches.PDWN2 = 0;
	/* Commit the switch state */
	DeviceWrite(chip->port.I2cAddr, regSwitches0, 1,
		&chip->port.Registers.Switches.byte[0]);
	fusb_GPIO_Cleanup();
	/* keep the cc open status 20ms */
	mdelay(20);
	ret = fusb_I2C_WriteData((FSC_U8)regReset, length, &reset);
	if (ret != 0)
		FUSB_LOG("device Reset failed, ret = %d\n", ret);
#endif
}


/*******************************************************************************
 * Driver macros
 ******************************************************************************/
module_init(fusb30x_init);                                                      // Defines the module's entrance function
module_exit(fusb30x_exit);                                                      // Defines the module's exit function

MODULE_LICENSE("GPL");                                                          // Exposed on call to modinfo
MODULE_DESCRIPTION("Fairchild FUSB30x Driver");                                 // Exposed on call to modinfo
MODULE_AUTHOR("Fairchild");                        								// Exposed on call to modinfo
