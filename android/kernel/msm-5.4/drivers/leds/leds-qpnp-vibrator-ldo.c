// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) 2017-2020, The Linux Foundation. All rights reserved. */

#define pr_fmt(fmt)	"%s: " fmt, __func__

#include <linux/errno.h>
#include <linux/hrtimer.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/leds.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_device.h>
#include <linux/workqueue.h>
#include <linux/of_gpio.h>

#include <linux/gpio.h>
#include <linux/gpio/consumer.h>

/*
 * Define vibration periods: default(5sec), min(50ms), max(15sec) and
 * overdrive(30ms).
 */
#define QPNP_VIB_MIN_PLAY_MS		50
#define QPNP_VIB_PLAY_MS		5000
#define QPNP_VIB_MAX_PLAY_MS		15000
#define QPNP_VIB_OVERDRIVE_PLAY_MS	30

struct vib_ldo_chip {
	struct led_classdev	cdev;
	struct mutex		lock;
	struct hrtimer		stop_timer;
	struct work_struct	vib_work;
	struct device_node  *nd;

	int  		vib_en_gpio;
	int			vmax_uV;
	int			ldo_uV;
	int			state;
	u64			vib_play_ms;
	bool		vib_enabled;
};

static inline int hq_vib_ldo_enable(struct vib_ldo_chip *chip, bool enable)
{

	if (chip->vib_enabled == enable)
		return 0;

	if (enable)
		gpio_set_value(chip->vib_en_gpio,1);
	else
		gpio_set_value(chip->vib_en_gpio,0); 

	chip->vib_enabled = enable;

	return 0;
}

static int hq_vibrator_play_on(struct vib_ldo_chip *chip)
{
	
	hq_vib_ldo_enable(chip,true);

	return 0;
}

static void hq_vib_work(struct work_struct *work)
{
	struct vib_ldo_chip *chip = container_of(work, struct vib_ldo_chip,
						vib_work);

	if (chip->state) {
	    if (!chip->vib_enabled)
		     hq_vibrator_play_on(chip);

		pr_err("%s state = %d, time = %llums\n", __FUNCTION__,chip->state, chip->vib_play_ms);
        hrtimer_start(&chip->stop_timer,
				      ms_to_ktime(chip->vib_play_ms),
				      HRTIMER_MODE_REL);
	} else {
		hq_vib_ldo_enable(chip, false);
	}
}

static enum hrtimer_restart vib_stop_timer(struct hrtimer *timer)
{
	struct vib_ldo_chip *chip = container_of(timer, struct vib_ldo_chip,
					     stop_timer);

	chip->state = 0;
	schedule_work(&chip->vib_work);
	return HRTIMER_NORESTART;
}

static ssize_t hq_vib_show_state(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct led_classdev *cdev = dev_get_drvdata(dev);
	struct vib_ldo_chip *chip = container_of(cdev, struct vib_ldo_chip,
						cdev);

	return scnprintf(buf, PAGE_SIZE, "%d\n", chip->vib_enabled);
}

static ssize_t hq_vib_store_state(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	/* At present, nothing to do with setting state */
	return count;
}

static ssize_t hq_vib_show_duration(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct led_classdev *cdev = dev_get_drvdata(dev);
	struct vib_ldo_chip *chip = container_of(cdev, struct vib_ldo_chip,
						cdev);
	ktime_t time_rem;
	s64 time_ms = 0;

	if (hrtimer_active(&chip->stop_timer)) {
		time_rem = hrtimer_get_remaining(&chip->stop_timer);
		time_ms = ktime_to_ms(time_rem);
	}

	return scnprintf(buf, PAGE_SIZE, "%lld\n", time_ms);
}

static ssize_t hq_vib_store_duration(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct led_classdev *cdev = dev_get_drvdata(dev);
	struct vib_ldo_chip *chip = container_of(cdev, struct vib_ldo_chip,
						cdev);
	u32 val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret < 0)
		return ret;

	/* setting 0 on duration is NOP for now */
	if (val <= 0)
		return count;

	if (val < QPNP_VIB_MIN_PLAY_MS)
		val = QPNP_VIB_MIN_PLAY_MS;

	if (val > QPNP_VIB_MAX_PLAY_MS)
		val = QPNP_VIB_MAX_PLAY_MS;

	mutex_lock(&chip->lock);
	chip->vib_play_ms = val;
	mutex_unlock(&chip->lock);

	return count;
}

static ssize_t hq_vib_show_activate(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	/* For now nothing to show */
	return scnprintf(buf, PAGE_SIZE, "%d\n",0);
}

static ssize_t hq_vib_store_activate(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct led_classdev *cdev = dev_get_drvdata(dev);
	struct vib_ldo_chip *chip = container_of(cdev, struct vib_ldo_chip,
						cdev);
	u32 val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret < 0)
		return ret;

	if (val != 0 && val != 1)
		return count;

	mutex_lock(&chip->lock);
	hrtimer_cancel(&chip->stop_timer);
	chip->state = val;
	pr_err("state = %d, time = %llums\n", chip->state, chip->vib_play_ms);
	mutex_unlock(&chip->lock);
	schedule_work(&chip->vib_work);

	return count;
}

static ssize_t hq_vib_show_vmax(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return 0;
}

static ssize_t hq_vib_store_vmax(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	return 0;
}

static struct device_attribute hq_vib_attrs[] = {
	__ATTR(state, 0664, hq_vib_show_state, hq_vib_store_state),
	__ATTR(duration, 0664, hq_vib_show_duration, hq_vib_store_duration),
	__ATTR(activate, 0664, hq_vib_show_activate, hq_vib_store_activate),
	__ATTR(vmax_mv, 0664, hq_vib_show_vmax, hq_vib_store_vmax),
};


static int hq_vib_parse_dt(struct platform_device *pdev)
{
	int ret;

	struct device_node *of_node = pdev->dev.of_node;
	ret = of_get_named_gpio(of_node,"vib-ldo-gpio",0);

	return ret;
}

/* Dummy functions for brightness */
static enum led_brightness hq_vib_brightness_get(struct led_classdev *cdev)
{
	return 0;
}

static void hq_vib_brightness_set(struct led_classdev *cdev,
			enum led_brightness level)
{
}

static int hq_vibrator_ldo_suspend(struct device *dev)
{
	struct vib_ldo_chip *chip = dev_get_drvdata(dev);

	mutex_lock(&chip->lock);
	hrtimer_cancel(&chip->stop_timer);
	cancel_work_sync(&chip->vib_work);
	hq_vib_ldo_enable(chip, false);
	mutex_unlock(&chip->lock);

	return 0;
}
static SIMPLE_DEV_PM_OPS(hq_vibrator_ldo_pm_ops, hq_vibrator_ldo_suspend,
			NULL);

static int hq_vibrator_ldo_probe(struct platform_device *pdev)
{
	struct vib_ldo_chip *chip;
	int i, ret;

	chip = devm_kzalloc(&pdev->dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->vib_play_ms = QPNP_VIB_PLAY_MS;
	mutex_init(&chip->lock);
	INIT_WORK(&chip->vib_work, hq_vib_work);

	hrtimer_init(&chip->stop_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	chip->stop_timer.function = vib_stop_timer;
	dev_set_drvdata(&pdev->dev, chip);

	chip->cdev.name = "vibrator";
	chip->cdev.brightness_get = hq_vib_brightness_get;
	chip->cdev.brightness_set = hq_vib_brightness_set;
	chip->cdev.max_brightness = 100;
	chip->vib_en_gpio = hq_vib_parse_dt(pdev);

	if (gpio_is_valid(chip->vib_en_gpio)){
		ret = gpio_request(chip->vib_en_gpio,"vib_en_ldo");
		if(ret){
			pr_err("Error in request gpio, chip->vib_en_gpio=%d\n", chip->vib_en_gpio);
			goto fail;
		}
	}

	gpio_direction_output(chip->vib_en_gpio, 0);

	ret = devm_led_classdev_register(&pdev->dev, &chip->cdev);
	if (ret < 0) {
		pr_err("Error in registering led class device, ret=%d\n", ret);
		goto fail;
	}

	for (i = 0; i < ARRAY_SIZE(hq_vib_attrs); i++) {
		ret = sysfs_create_file(&chip->cdev.dev->kobj,
				&hq_vib_attrs[i].attr);
		if (ret < 0) {
			dev_err(&pdev->dev, "Error in creating sysfs file, ret=%d\n",
				ret);
			goto sysfs_fail;
		}
	}

	return 0;

sysfs_fail:
	for (--i; i >= 0; i--)
		sysfs_remove_file(&chip->cdev.dev->kobj,
				&hq_vib_attrs[i].attr);
fail:
	mutex_destroy(&chip->lock);
	dev_set_drvdata(&pdev->dev, NULL);
	return ret;
}

static int hq_vibrator_ldo_remove(struct platform_device *pdev)
{
	struct vib_ldo_chip *chip = dev_get_drvdata(&pdev->dev);

	hrtimer_cancel(&chip->stop_timer);
	cancel_work_sync(&chip->vib_work);
	mutex_destroy(&chip->lock);
	dev_set_drvdata(&pdev->dev, NULL);

	return 0;
}

static const struct of_device_id vibrator_ldo_match_table[] = {
	{ .compatible = "hq,hq-vibrator-ldo" },
	{ /* sentinel */ },
};
MODULE_DEVICE_TABLE(of, vibrator_ldo_match_table);

static struct platform_driver hq_vibrator_ldo_driver = {
	.driver	= {
		.name		= "hq,qpnp-vibrator-ldo",
		.of_match_table	= vibrator_ldo_match_table,
		.pm		= &hq_vibrator_ldo_pm_ops,
	},
	.probe	= hq_vibrator_ldo_probe,
	.remove	= hq_vibrator_ldo_remove,
};
module_platform_driver(hq_vibrator_ldo_driver);

MODULE_DESCRIPTION("HQ Vibrator-LDO driver");
MODULE_LICENSE("GPL v2");
