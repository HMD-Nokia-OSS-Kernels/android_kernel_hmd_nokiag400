/*
* File:   fusb30x_global.h
* Company: Fairchild Semiconductor
*
* Created on September 11, 2015, 15:28 AM
*/

#ifndef FUSB30X_TYPES_H
#define FUSB30X_TYPES_H

// #define USE_QUEUE_WORK
#include <linux/i2c.h>                              // i2c_client, spinlock_t
#include <linux/hrtimer.h>                          // hrtimer
#include <linux/semaphore.h>
#ifdef USE_QUEUE_WORK
#include <linux/workqueue.h>
#include <linux/pm_wakeup.h>
#else
#include <linux/workqueue.h>
#include <linux/kthread.h>
#include <linux/cpu.h>
#include <linux/version.h>
#include <linux/sched/types.h>
#include <linux/sched/clock.h>
#include <linux/types.h>
#endif
#include <linux/extcon.h>
#include <linux/pinctrl/consumer.h>
#include <linux/usb/typec.h>
#include "FSCTypes.h"                               // FUSB30x custom types

#include "../core/Port.h"                                   // Port object
#include "../core/modules/dpm.h"
#include "../../../../power/supply/mmi_charger.h"

#ifdef FSC_DEBUG
#include <linux/debugfs.h>

#define FSC_HOSTCOMM_BUFFER_SIZE    64              // Length of the hostcomm buffer
#endif // FSC_DEBUG

struct fusb_excon_power_supply{
	struct mmi_charger *mmi_chg;
	struct power_supply * psy;
};
struct fusb30x_chip                                 // Contains data required by this driver
{
    struct mutex lock;                              // Synchronization lock
    struct wakeup_source fusb302_wakelock;          // wake lock

    struct wakeup_source otg_wakelock;              // otg lock

    struct semaphore suspend_lock;

#ifdef FSC_DEBUG
    FSC_U8 dbgTimerTicks;                           // Count of timer ticks
    FSC_U8 dbgTimerRollovers;                       // Timer tick counter rollover counter
    FSC_U8 dbgSMTicks;                              // Count of state machine ticks
    FSC_U8 dbgSMRollovers;                          // State machine tick counter rollover counter
    FSC_S32 dbg_gpio_StateMachine;                  // Gpio that toggles every time the state machine is triggered
    FSC_BOOL dbg_gpio_StateMachine_value;           // Value of sm toggle state machine
    char HostCommBuf[FSC_HOSTCOMM_BUFFER_SIZE];     // Buffer used to communicate with HostComm

    struct dentry *debugfs_parent;                  // Parent for DebugFS entry
#endif // FSC_DEBUG

    /* Internal config data */
    FSC_S32 InitDelayMS;                            // Number of milliseconds to wait before initializing the fusb30x
    FSC_S32 numRetriesI2C;                          // Number of times to retry I2C reads/writes
    struct delayed_work apsd_recheck_work;
    int usb_state;

    /* I2C */
    struct i2c_client* client;                      // I2C client provided by kernel
    FSC_BOOL use_i2c_blocks;                        // True if I2C_FUNC_SMBUS_I2C_BLOCK is supported

    /* GPIO */
    FSC_S32 gpio_VBus5V;                            // VBus 5V GPIO pin
    FSC_BOOL gpio_VBus5V_value;                     // true if active, false otherwise
    FSC_S32 gpio_VBusOther;                         // VBus other GPIO pin (eg. VBus 12V) (NOTE: Optional feature - if set to <0 during GPIO init, then feature is disabled)
    FSC_BOOL gpio_VBusOther_value;                  // true if active, false otherwise
    FSC_S32 gpio_IntN;                              // INT_N GPIO pin

    FSC_S32 gpio_IntN_irq;                          // IRQ assigned to INT_N GPIO pin
    FSC_S32 gpio_Discharge;                         // Discharge GPIO pin
    FSC_BOOL gpio_Discharge_value;                  // true if active, false otherwise

#ifdef USE_QUEUE_WORK
    /* Threads */
    struct work_struct sm_worker;                   // Main state machine actions
    struct workqueue_struct *highpri_wq;
#else
	struct kthread_worker irq_worker;
	struct kthread_work irq_work;
#endif
	struct task_struct *irq_worker_task;
	struct wakeup_source irq_wake_lock;


    FSC_BOOL queued;

    /* Timers */
    struct hrtimer sm_timer;                        // High-resolution timer for the state machine

    /* Port Object */
    struct Port port;
    DevicePolicyPtr_t dpm;
    struct extcon_dev	*extcon;
    struct regulator	*vbus;
    struct regulator	*vconn;
    FSC_BOOL	is_vbus_present;
    struct power_supply         *usb_psy;
    struct power_supply         *pogo_psy;
    struct dual_role_phy_instance *dual_role;
    struct dual_role_phy_desc   *dr_desc;

    struct typec_capability	typec_caps;
    struct typec_port	*typec_port;
    struct typec_partner	*partner;
    struct typec_partner_desc partner_desc;
    struct usb_pd_identity	partner_identity;


	FSC_BOOL during_port_type_swap;
	PortConfig_t bak_port_config;
    FSC_BOOL during_drpr_swap;

#ifdef CONFIG_PINCTRL
    struct pinctrl	*pinctrl_int;
    struct pinctrl_state	*pinctrl_state_int;
#endif
    struct delayed_work extcon_delay_work;
    struct fusb_excon_power_supply charger_extcon;

    struct delayed_work set_pd_power_cap;

};

extern struct fusb30x_chip* g_chip;

struct fusb30x_chip* fusb30x_GetChip(void);         // Getter for the global chip structure
void fusb30x_SetChip(struct fusb30x_chip* newChip); // Setter for the global chip structure

#endif /* FUSB30X_TYPES_H */
