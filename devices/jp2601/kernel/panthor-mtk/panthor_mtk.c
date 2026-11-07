// SPDX-License-Identifier: GPL-2.0
/* Panthor on MediaTek's MT6858: MediaTek's gpufreq modules and the GPUEB firmware own the GPU's
 * clocks, voltage and power, and choose its frequency themselves. In place of
 * panthor_devfreq.c: nothing to scale from here, so nothing to do but the power.
 */
#include "panthor_device.h"
#include "panthor_devfreq.h"

/* mtk_gpufreq_wrapper's: as mali_kbase calls it, 1 is on and 0 is off. */
extern int gpufreq_power_control(int power);

int panthor_devfreq_init(struct panthor_device *ptdev)
{
	return 0;
}

int panthor_devfreq_resume(struct panthor_device *ptdev)
{
	return 0;
}

int panthor_devfreq_suspend(struct panthor_device *ptdev)
{
	return 0;
}

void panthor_devfreq_record_busy(struct panthor_device *ptdev)
{
}

void panthor_devfreq_record_idle(struct panthor_device *ptdev)
{
}

int panthor_mtk_power(struct panthor_device *ptdev, bool on)
{
	int ret = gpufreq_power_control(on ? 1 : 0);

	if (ret < 0)
		drm_err(&ptdev->base, "gpufreq_power_control(%d): %d\n", on, ret);
	return ret < 0 ? ret : 0;
}
