# 0050: The Jolla Phone: Jolla's boot and kernel, our root and GPU driver

- Status: accepted (2026-11-07)
- Date: 2026-11-07

## Context

The Jolla Phone (2026), `jp2601`, is the second hardware target: MediaTek MT6858, Mali-G610 MC2,
kernel 6.12.38 and Android 16 vendor files. Its bootloader unlocks. We have found no kernel
source from Jolla, so we can't build its kernel. Hyprland on software rendering takes four
cores and still lags.

## Decision

- **No boot partition is written.** Jolla's `init_boot` mounts the LVM volume `sailfish/root` on
  `userdata` and starts what it finds, so Mobarchy's root is such a volume (see
  `devices/jp2601/README.md`). Recovery and fastboot stay as they came.
- **Panthor as a module, built outside the kernel** (`devices/jp2601/kernel/panthor-mtk`): from
  Google's source of the same version (`android16-6.12-2025-08_r1`), with Jolla's config and the
  same clang (r536225). Symbol versions come from Jolla's kernel image and modules, so a
  mismatch shows at build time. DRM's scheduler, GPUVM and exec helpers aren't in the kernel, so
  they are in the module.
- **MediaTek's modules keep the GPU's power and frequency.** Panthor asks
  `gpufreq_power_control()` for power as `mali_kbase` does, and has no clocks or devfreq of its own.
- **Loaded only through `mobarchy-gpu.service`**, with the crash guard from comet. `panthor` is
  blacklisted so that udev can't load it by alias past that guard.
- **Packages from current Arch** for now: comet's repository is frozen against older ones.

## Consequences

- Frequency isn't under our control: what the GPUEB firmware does without `ged`'s requests isn't
  measured. Nor are heat, battery or long-term stability.
- The module depends on Jolla's kernel staying as it is: Sailfish's updates aren't coming to
  this phone anyway, but a new kernel means a new build.
- Config options only Jolla's tree has, and Rust, are absent from the build (the `build` script
  lists what it accepts). A struct changed by Jolla's own patches would not be caught.
