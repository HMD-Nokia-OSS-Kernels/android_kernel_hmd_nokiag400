#ifndef __MMI_BATTERY_H__
#define __MMI_BATTERY_H__

#define BATTERY_DRV_MAX_COUNT          (3)

struct battery_info_ops {
    char *battery_info_name;
    int (*battery_info_status) (void);
    int (*battery_info_driver_init) (void);
    int (*battery_info_cycle_count) (void);
    int (*battery_info_capacity) (void);
    int (*battery_info_health) (void);
    int (*battery_info_voltage) (void);
    int (*battery_info_current_now) (void);
    int (*battery_info_temp) (void);
    int (*battery_info_present) (void);
};
extern int battery_driver_add(struct battery_info_ops *battery_driver_info);

#endif