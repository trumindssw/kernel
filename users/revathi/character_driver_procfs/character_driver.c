
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/proc_fs.h>
#include <linux/workqueue.h>
#include <linux/jiffies.h>
#include <linux/timekeeping.h>
#include <linux/time64.h>
#include <linux/uaccess.h>
#include <linux/atomic.h>
#include <linux/spinlock.h>
#include <linux/string.h>

#define RUN_DURATION (5 * 60 * HZ)

struct activity {
    struct delayed_work dwork;

    char name[10];
    unsigned int interval;
    unsigned long stop_time;

    atomic_t enabled;

    char last_time[64];
    spinlock_t time_lock;
};

static struct proc_dir_entry *c1_dir;

static struct activity act1;
static struct activity act2;

/* Periodic activity handler */
static void activity_handler(struct work_struct *work)
{
    struct activity *act =
        container_of(to_delayed_work(work),
                     struct activity, dwork);

    struct timespec64 ts;
    struct tm tm;
    char time_buf[64];
    unsigned long flags;

    /* Check activity status */
    if (!atomic_read(&act->enabled))
        return;

    /* Check five-minute limit */
    if (time_after_eq(jiffies, act->stop_time)) {

        atomic_set(&act->enabled, 0);

        pr_info("C1/%s: DISABLED (5-minute limit)\n",
                act->name);
        return;
    }

    /* Get current system time */
    ktime_get_real_ts64(&ts);

    /* Convert UTC to IST */
    time64_to_tm(ts.tv_sec + 19800, 0, &tm);

    snprintf(time_buf, sizeof(time_buf),
             "%02d:%02d:%02d IST",
             tm.tm_hour, tm.tm_min, tm.tm_sec);

    spin_lock_irqsave(&act->time_lock, flags);

    strscpy(act->last_time, time_buf,
            sizeof(act->last_time));

    spin_unlock_irqrestore(&act->time_lock, flags);

    /* Check status before printing */
    if (!atomic_read(&act->enabled))
        return;

    pr_info("C1/%s: ENABLED | Time: %s\n",
            act->name, time_buf);

    /* Schedule next execution */
    if (atomic_read(&act->enabled) &&
        time_before(jiffies + act->interval * HZ,
                    act->stop_time)) {

        schedule_delayed_work(&act->dwork,
                              act->interval * HZ);
    }
}

/* Read proc entry */
static ssize_t activity_read(struct file *file,
                             char __user *buffer,
                             size_t count,
                             loff_t *ppos)
{
    struct activity *act = pde_data(file_inode(file));

    char temp[128];
    char last[64];
    unsigned long flags;
    int len;

    spin_lock_irqsave(&act->time_lock, flags);

    strscpy(last, act->last_time, sizeof(last));

    spin_unlock_irqrestore(&act->time_lock, flags);

    len = snprintf(temp, sizeof(temp),
                   "Activity: %s\n"
                   "Status: %s\n"
                   "Interval: %u seconds\n"
                   "Last Execution: %s\n",
                   act->name,
                   atomic_read(&act->enabled) ?
                   "ENABLED" : "DISABLED",
                   act->interval,
                   last);

    return simple_read_from_buffer(buffer, count,
                                   ppos, temp, len);
}

/* Write enable or disable */
static ssize_t activity_write(struct file *file,
                              const char __user *buffer,
                              size_t count,
                              loff_t *ppos)
{
    struct activity *act = pde_data(file_inode(file));

    char command[16];

    if (count == 0 || count >= sizeof(command))
        return -EINVAL;

    if (copy_from_user(command, buffer, count))
        return -EFAULT;

    command[count] = '\0';

    strim(command);

    if (!strcmp(command, "disable")) {

        /* Stop future executions */
        atomic_set(&act->enabled, 0);

        /* Cancel pending/running work */
        cancel_delayed_work_sync(&act->dwork);

        pr_info("C1/%s: DISABLED by user\n", act->name);

    } else if (!strcmp(command, "enable")) {

        /* Check five-minute deadline */
        if (time_after_eq(jiffies, act->stop_time))
            return -ETIME;

        /* Enable only if currently disabled */
        if (atomic_cmpxchg(&act->enabled, 0, 1) == 0) {

            schedule_delayed_work(&act->dwork,
                                  act->interval * HZ);

            pr_info("C1/%s: ENABLED by user\n", act->name);
        }

    } else {
        return -EINVAL;
    }

    return count;
}

/* Proc operations */
static const struct proc_ops activity_ops = {
    .proc_read  = activity_read,
    .proc_write = activity_write,
};

/* Initialize activity */
static void setup_activity(struct activity *act,
                           const char *name,
                           unsigned int interval,
                           unsigned long stop_time)
{
    strscpy(act->name, name, sizeof(act->name));

    act->interval = interval;
    act->stop_time = stop_time;

    atomic_set(&act->enabled, 1);

    strscpy(act->last_time, "Not executed yet",
            sizeof(act->last_time));

    spin_lock_init(&act->time_lock);

    INIT_DELAYED_WORK(&act->dwork, activity_handler);
}

/* Module initialization */
static int __init character_driver_init(void)
{
    unsigned long stop_time;

    pr_info("C1: Driver initialized\n");

    stop_time = jiffies + RUN_DURATION;

    /* Create /proc/C1 */
    c1_dir = proc_mkdir("C1", NULL);

    if (!c1_dir)
        return -ENOMEM;

    /* Configure Act1 and Act2 */
    setup_activity(&act1, "Act1", 5, stop_time);
    setup_activity(&act2, "Act2", 3, stop_time);

    /* Create Act1 proc entry */
    if (!proc_create_data("Act1", 0666, c1_dir,
                          &activity_ops, &act1))
        goto error;

    /* Create Act2 proc entry */
    if (!proc_create_data("Act2", 0666, c1_dir,
                          &activity_ops, &act2))
        goto error;

    /* Start both activities */
    schedule_delayed_work(&act1.dwork, 5 * HZ);
    schedule_delayed_work(&act2.dwork, 3 * HZ);

    pr_info("C1/Act1: ENABLED - every 5 seconds\n");
    pr_info("C1/Act2: ENABLED - every 3 seconds\n");
    pr_info("C1: Automatic stop after 5 minutes\n");

    return 0;

error:
    proc_remove(c1_dir);
    return -ENOMEM;
}

/* Module cleanup */
static void __exit character_driver_exit(void)
{
    atomic_set(&act1.enabled, 0);
    atomic_set(&act2.enabled, 0);

    cancel_delayed_work_sync(&act1.dwork);
    cancel_delayed_work_sync(&act2.dwork);

    proc_remove(c1_dir);

    pr_info("C1: Driver removed\n");
}

module_init(character_driver_init);
module_exit(character_driver_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Revathi");
MODULE_DESCRIPTION("Periodic procfs activities with enable/disable control");

