#!/usr/bin/env python3
"""The changes to the kernel's Panthor for MT6858, on the copy in the current directory."""
from pathlib import Path


def edit(name, *changes):
    path = Path(name)
    text = path.read_text()
    for old, new in changes:
        assert old in text, (name, old)
        text = text.replace(old, new)
    path.write_text(text)


# No clocks to ask for: gpufreq has them. (NULL clocks are allowed, and do nothing.)
edit("panthor_device.c",
     ('ptdev->clks.core = devm_clk_get(ptdev->base.dev, NULL);',
      'ptdev->clks.core = devm_clk_get_optional(ptdev->base.dev, NULL);'),
     ('int panthor_device_resume(struct device *dev)\n{',
      'extern int panthor_mtk_power(struct panthor_device *ptdev, bool on);\n\n'
      'int panthor_device_resume(struct device *dev)\n{'),
     ('	ret = clk_prepare_enable(ptdev->clks.core);',
      '	ret = panthor_mtk_power(ptdev, true);\n	if (ret)\n		return ret;\n\n'
      '	ret = clk_prepare_enable(ptdev->clks.core);'))
source = Path("panthor_device.c").read_text()
tail = "	clk_disable_unprepare(ptdev->clks.core);\n"
assert source.count(tail) == 2, source.count(tail)
Path("panthor_device.c").write_text(tail.join(
    source.split(tail)) .replace(tail, tail + "	panthor_mtk_power(ptdev, false);\n"))

# The device tree's names (mali_kbase's), and the compatible.
edit("panthor_gpu.c", ('"gpu"', '"GPU"'))
edit("panthor_mmu.c", ('platform_get_irq_byname(to_platform_device(ptdev->base.dev), "mmu")',
                       'platform_get_irq_byname(to_platform_device(ptdev->base.dev), "MMU")'))
edit("panthor_fw.c", ('platform_get_irq_byname(to_platform_device(ptdev->base.dev), "job")',
                      'platform_get_irq_byname(to_platform_device(ptdev->base.dev), "JOB")'))
edit("panthor_drv.c",
     ('{ .compatible = "arm,mali-valhall-csf" },',
      '{ .compatible = "arm,mali-valhall-csf" },\n	{ .compatible = "mediatek,mali" },'),
     ('static int __init panthor_init(void)\n{\n',
      'extern int drm_sched_fence_slab_init(void);\nextern void drm_sched_fence_slab_fini(void);\n\n'
      'static int __init panthor_init(void)\n{\n'
      '	int sched_ret = drm_sched_fence_slab_init();\n\n	if (sched_ret)\n		return sched_ret;\n'),
     ('static void __exit panthor_exit(void)\n{\n',
      'static void __exit panthor_exit(void)\n{\n	drm_sched_fence_slab_fini();\n'))

# One module has one init: the scheduler's slab comes from Panthor's.
edit("sched_fence.c",
     ('static int __init drm_sched_fence_slab_init(void)', 'int drm_sched_fence_slab_init(void)'),
     ('static void __exit drm_sched_fence_slab_fini(void)', 'void drm_sched_fence_slab_fini(void)'),
     ('module_init(drm_sched_fence_slab_init);\n', ''),
     ('module_exit(drm_sched_fence_slab_fini);\n', ''))
