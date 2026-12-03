
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/workqueue.h>
#include <linux/jiffies.h>
#include <linux/timekeeping.h>
#include <linux/time64.h>
#include <linux/atomic.h>

#define RUN_TIME (300 * HZ)

static struct kobject *c1_kobj;
static unsigned long stop_time;

struct activity {
    struct delayed_work work;
    unsigned int interval;
    atomic_t enabled;
    const char *name;
};

static struct activity act1;
static struct activity act2;

/* Periodically print the current time */
static void activity_function(struct work_struct *work)
{
    struct activity *act =
        container_of(to_delayed_work(work),
                     struct activity, work);

    struct timespec64 ts;
    struct tm tm;

    if (!atomic_read(&act->enabled))
        return;

    if (time_after_eq(jiffies, stop_time)) {
        atomic_set(&act->enabled, 0);
        pr_info("C1: %s stopped after 5 minutes\n",
                act->name);
        return;
    }

    ktime_get_real_ts64(&ts);
    //time64_to_tm(ts.tv_sec, 0, &tm);
   time64_to_tm(ts.tv_sec + 19800, 0, &tm);
    pr_info("C1: %s - %02d:%02d:%02d\n",
            act->name,
            tm.tm_hour,
            tm.tm_min,
            tm.tm_sec);

    if (atomic_read(&act->enabled) &&
        time_before(jiffies, stop_time)) {
        schedule_delayed_work(
            &act->work, act->interval * HZ);
    }
}

/* Act1: Read */
static ssize_t act1_show(struct kobject *kobj,
                         struct kobj_attribute *attr,
                         char *buf)
{
    return sysfs_emit(buf, "Act1 is %s\n",
        atomic_read(&act1.enabled) ? "enabled" : "disabled");
}

/* Act1: Write */
static ssize_t act1_store(struct kobject *kobj,
                          struct kobj_attribute *attr,
                          const char *buf, size_t count)
{
    int value;
    int ret;

    ret = kstrtoint(buf, 10, &value);
    if (ret)
        return ret;

    if (value != 0 && value != 1)
        return -EINVAL;

    if (value == 1) {
        if (time_after_eq(jiffies, stop_time))
            return -ETIME;

        if (atomic_cmpxchg(&act1.enabled, 0, 1) == 0)
            schedule_delayed_work(&act1.work, 5 * HZ);
    } else {
        atomic_set(&act1.enabled, 0);
        cancel_delayed_work_sync(&act1.work);
    }

    return count;
}

/* Act2: Read */
static ssize_t act2_show(struct kobject *kobj,
                         struct kobj_attribute *attr,
                         char *buf)
{
    return sysfs_emit(buf, "Act2 is %s\n",
        atomic_read(&act2.enabled) ? "enabled" : "disabled");
}

/* Act2: Write */
static ssize_t act2_store(struct kobject *kobj,
                          struct kobj_attribute *attr,
                          const char *buf, size_t count)
{
    int value;
    int ret;

    ret = kstrtoint(buf, 10, &value);
    if (ret)
        return ret;

    if (value != 0 && value != 1)
        return -EINVAL;

    if (value == 1) {
        if (time_after_eq(jiffies, stop_time))
            return -ETIME;

        if (atomic_cmpxchg(&act2.enabled, 0, 1) == 0)
            schedule_delayed_work(&act2.work, 3 * HZ);
    } else {
        atomic_set(&act2.enabled, 0);
        cancel_delayed_work_sync(&act2.work);
    }

    return count;
}

/* Create read/write sysfs attributes */
static struct kobj_attribute act1_attr =
    __ATTR(Act1, 0664, act1_show, act1_store);

static struct kobj_attribute act2_attr =
    __ATTR(Act2, 0664, act2_show, act2_store);

static struct attribute *c1_attrs[] = {
    &act1_attr.attr,
    &act2_attr.attr,
    NULL,
};

static const struct attribute_group c1_attr_group = {
    .attrs = c1_attrs,
};

/* Module initialization */
static int __init c1_init(void)
{
    int ret;

    pr_info("C1: Initializing sysfs driver\n");

    stop_time = jiffies + RUN_TIME;

    act1.name = "Act1";
    act1.interval = 5;
    atomic_set(&act1.enabled, 1);
    INIT_DELAYED_WORK(&act1.work, activity_function);

    act2.name = "Act2";
    act2.interval = 3;
    atomic_set(&act2.enabled, 1);
    INIT_DELAYED_WORK(&act2.work, activity_function);

    c1_kobj = kobject_create_and_add("C1", kernel_kobj);
    if (!c1_kobj)
        return -ENOMEM;

    ret = sysfs_create_group(c1_kobj, &c1_attr_group);
    if (ret) {
        kobject_put(c1_kobj);
        return ret;
    }

    /* Start both activities */
    schedule_delayed_work(&act1.work, 5 * HZ);
    schedule_delayed_work(&act2.work, 3 * HZ);

    pr_info("C1: Sysfs driver initialized\n");

    return 0;
}

/* Module cleanup */
static void __exit c1_exit(void)
{
    atomic_set(&act1.enabled, 0);
    atomic_set(&act2.enabled, 0);

    cancel_delayed_work_sync(&act1.work);
    cancel_delayed_work_sync(&act2.work);

    sysfs_remove_group(c1_kobj, &c1_attr_group);
    kobject_put(c1_kobj);

    pr_info("C1: Sysfs driver unloaded\n");
}

module_init(c1_init);
module_exit(c1_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Shiny");
MODULE_DESCRIPTION("Sysfs driver with two periodic activities");
