#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/gpio.h>
#include <linux/err.h>
#include <linux/init.h>


static unsigned int det_pin_no;

static ssize_t show_sim_status(struct device *dev, struct device_attribute *attr, char *buf)
{
    return sprintf(buf, "status:%d\n", gpio_get_value(det_pin_no));
}

static DEVICE_ATTR(status, 0444, show_sim_status, NULL);

static struct attribute *sim_attributes[] = {
    &dev_attr_status.attr,
    NULL
};

static struct attribute_group sim_attribute_group = {
    .attrs = sim_attributes
};

static int sim_tray_det_pin(struct device *dev)
{
	struct device_node *np;

	if (!dev)
		return -ENODEV;

	np = dev->of_node;
	det_pin_no = of_get_named_gpio(np, "qcom,sdcard-detect-pin-no", 0);
	pr_err("det_pin_no=%d\n",det_pin_no);
	if (!gpio_is_valid(det_pin_no)) {
		printk("Invalid GPIO, det_pin_no:%d",
			det_pin_no);
		return -EINVAL;
	}

	return 0;
}

static int det_pin_probe(struct platform_device *pdev)
{
    int ret = -1;
    ret = sysfs_create_group(&(pdev->dev.kobj), &sim_attribute_group);
    if (ret) {
        pr_err("[zqq] sysfs_create_group failed! (ret=%d)\n", ret);
        goto err;
    }
	if (pdev->dev.of_node) {
		ret = sim_tray_det_pin(&pdev->dev);
		if (ret < 0)
			return -EINVAL;
	}
	pr_err("[zqq] det_pin_probe ok!\n");
err:
    return ret;
}

static int sim_tray_driver_remove(struct platform_device *pdev)
{
    sysfs_remove_group(&(pdev->dev.kobj), &sim_attribute_group);

    return 0;
}

static const struct of_device_id msm_detpin_dt_match[] = {
    { .compatible = "qcom,sdcard-detect-pin", },
    { },
};
MODULE_DEVICE_TABLE(of, msm_detpin_dt_match);

static struct platform_driver sim_tray_driver = {
	.driver = {
		.name = "status",
		.owner = THIS_MODULE,
		.of_match_table = msm_detpin_dt_match,
	},
	.probe = det_pin_probe,
	.remove = sim_tray_driver_remove,
};

static int __init sim_tray_init(void)
{
    int ret = -1;
	pr_info("sim_tray driver init...\n");
    ret = platform_driver_register(&sim_tray_driver);
    if (ret) {
        pr_err("[zqq] sim_tray_driver registed failed! (ret=%d)\n", ret);
    }

    return ret;
}

static void __exit det_pin_remove(void)
{
    platform_driver_unregister(&sim_tray_driver);
}


module_init(sim_tray_init);
module_exit(det_pin_remove);

MODULE_DESCRIPTION("Sim stray driver");
MODULE_LICENSE("GPL");



