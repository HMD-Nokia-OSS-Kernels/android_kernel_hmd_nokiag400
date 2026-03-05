#ifndef __DEBUG_LOG_H__
#define __DEBUG_LOG_H__

#define     M_SC_CHG_HEAD    "[sc89890h_master_charge]"
#define     S_SC_CHG_HEAD    "[sc89890h_slave_charge]"
#define     M_SGM_CHG_HEAD    "[sgm4154x_master_charge]"
#define     S_SGM_CHG_HEAD    "[sgm4154x_slave_charge]"

#define     SM5602_FG_HEAD    "[FG_SM5602]"
#define     CW2217_FG_HEAD    "[FG_CW2217]"

#define     FUNC_HEAD(fmt)      "%s: " fmt, __func__


#define     M_SC_LOGE(fmt, ...) \
        printk(KERN_ERR M_SC_CHG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     M_SC_LOGN(fmt, ...) \
        printk(KERN_NOTICE M_SC_CHG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     M_SC_LOGD(fmt, ...) \
        printk(KERN_DEBUG M_SC_CHG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     S_SC_LOGE(fmt, ...) \
        printk(KERN_ERR S_SC_CHG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     S_SC_LOGN(fmt, ...) \
        printk(KERN_NOTICE S_SC_CHG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     S_SC_LOGD(fmt, ...) \
        printk(KERN_DEBUG S_SC_CHG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     M_SGM_LOGE(fmt, ...) \
        printk(KERN_ERR M_SGM_CHG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     M_SGM_LOGN(fmt, ...) \
        printk(KERN_NOTICE M_SGM_CHG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     M_SGM_LOGD(fmt, ...) \
        printk(KERN_DEBUG M_SGM_CHG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     S_SGM_LOGE(fmt, ...) \
        printk(KERN_ERR S_SGM_CHG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     S_SGM_LOGN(fmt, ...) \
        printk(KERN_NOTICE S_SGM_CHG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     S_SGM_LOGD(fmt, ...) \
        printk(KERN_DEBUG S_SGM_CHG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     SM5602_LOGE(fmt, ...) \
        printk(KERN_ERR SM5602_FG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     SM5602_LOGN(fmt, ...) \
        printk(KERN_NOTICE SM5602_FG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     SM5602_LOGD(fmt, ...) \
        printk(KERN_DEBUG SM5602_FG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     CW2217_LOGE(fmt, ...) \
        printk(KERN_ERR CW2217_FG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     CW2217_LOGN(fmt, ...) \
        printk(KERN_NOTICE CW2217_FG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#define     CW2217_LOGD(fmt, ...) \
        printk(KERN_DEBUG CW2217_FG_HEAD FUNC_HEAD(fmt), ##__VA_ARGS__)

#endif