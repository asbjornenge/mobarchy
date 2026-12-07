// SPDX-License-Identifier: GPL-2.0
/*
 * comet's Bluetooth links kept through system suspend (ADR 0058).
 *
 * The kernel's Bluetooth core suspends a controller with the system (its PM notifier,
 * hci_suspend_sync): every connection is dropped and page scan paused, and without a
 * wakeup hook in the driver (an H4 UART here) it stays so until resume. A car then could
 * not keep or make its connection while the phone slept: it dropped every few seconds and
 * fell back to another phone. Android leaves the links to the controller, which wakes the
 * host itself (nitrous' host-wake interrupt, the chip's sleep mode): as it does here, set up
 * by /usr/lib/mobarchy/bluetooth.
 *
 * Drivers ask for that with HCI_QUIRK_NO_SUSPEND_NOTIFIER before registering; the H4 line
 * discipline does not, and the GKI tree is not patched (ADR 0007). So, once the controller
 * is up:  echo 1 > /sys/module/bt_keep_links/parameters/apply
 * which takes the controller's notifier out (and sets the quirk, as a driver would have).
 */
#include <linux/module.h>
#include <linux/suspend.h>
#include <net/bluetooth/bluetooth.h>
#include <net/bluetooth/hci_core.h>

static int apply_set(const char *val, const struct kernel_param *kp)
{
	/* (no source address: the first controller that is up whose address isn't this) */
	bdaddr_t none = {{ 0xff, 0xff, 0xff, 0xff, 0xff, 0xff }};
	struct hci_dev *hdev = hci_get_route(&none, BDADDR_ANY, BDADDR_BREDR);
	int ret = 0;

	if (!hdev)
		return -ENODEV;
	if (hdev->suspend_notifier.notifier_call) {
		ret = unregister_pm_notifier(&hdev->suspend_notifier);
		if (!ret)
			hdev->suspend_notifier.notifier_call = NULL;
	}
	set_bit(HCI_QUIRK_NO_SUSPEND_NOTIFIER, &hdev->quirks);
	if (!ret)
		bt_dev_info(hdev, "links kept through suspend");
	hci_dev_put(hdev);
	return ret;
}

static const struct kernel_param_ops apply_ops = {
	.set = apply_set,
};
module_param_cb(apply, &apply_ops, NULL, 0200);
MODULE_PARM_DESC(apply, "write 1: the controller that is up keeps its links through suspend");

MODULE_DESCRIPTION("comet: Bluetooth links kept through system suspend");
MODULE_LICENSE("GPL");
