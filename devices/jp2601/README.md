# Jolla Phone (2026), `jp2601`

Bringing up. MediaTek MT6858, Mali-G610, 12 GB, A/B, kernel 6.12.38 and Android 16 vendor
files, as Jolla ships them. No kernel source found yet (2026-11-07).

## How it boots

The bootloader and Jolla's `init_boot` are left as they are. The ramdisk's `/normal-init` runs
`/sbin/root-mount`, which activates the LVM group `sailfish` on `userdata` and mounts its
`root` volume; then it runs `switch_root` to `/sbin/preinit`, `/usr/sbin/init`, `/sbin/init`
or `/init`. It has nothing to do with Sailfish beyond these names, so Mobarchy's root is such
a volume, and no boot partition is written. `.fs-resized` at the root's top keeps
`root-mount` from resizing the volumes.

## Unlocking

Developer tools' "Enable bootloader unlocking", then `fastboot flashing unlock`. The question
on the screen stands for about 5 seconds, and Volume Up says yes. `fastboot` says OKAY either
way; `fastboot getvar unlocked` tells. **It empties `userdata`, which is where Sailfish lives.**

## Getting in when it doesn't boot

- Volume Up held while it starts: a menu (Volume Up moves, Volume Down confirms).
  - Recovery Mode: `Jolla Oy Recovery` on USB, RNDIS, `telnet 10.42.66.66`. Menu item 3 is a
    root shell, and from it `reboot2 bootloader` gives fastboot.
  - Fastboot Mode from this menu doesn't enumerate on USB (`error -71`); use the shell's way.
- `fastboot reboot recovery` ended in a normal boot, not recovery.
- Without a root, a normal boot says "Mounting root failed" and starts again, for ever.
