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

## What works (2026-11-07)

| | | |
|:-:|---|---|
| ✅ | Boot | Jolla's kernel and init_boot, Mobarchy's root on LVM, about 35 s to ssh |
| ✅ | USB network, ssh | `mob@172.16.42.1` |
| ✅ | Screen, touch, power key | Hyprland 0.57 and the shell |
| ✅ | GPU | Panthor and Mesa's Panfrost: `kernel/panthor-mtk`, ADR 0050; no frequency control of our own yet |
| ❌ | Wi-Fi | `WMT turn on WIFI fail`, also after `conninfra_loader`'s ioctls by hand |
| ❌ | Sound | See below |
| ❌ | Modem, cameras, fingerprint, deep sleep, tap to wake | Not looked at yet |
| 🟡 | Frigg | The agent runs; signing in isn't tried yet |

The panel comes on dark, having lost its level, until the level is written again; the driver
ignores the level it thinks it has. The shell does that at every screen on.

## Sound

Not working. WirePlumber is masked on the phone for now (`systemctl --user mask wireplumber`):
restarted, its probe of the card's 48 PCM devices ended in a kernel panic (2026-11-07, once, the
last log line an `mtk_afe_fe_hw_params` on an ETDM device). The amps' route isn't found yet:
`aplay` on Playback_1 (DL0) fails at hw_params with DL0 routed to I2SOUT1, 2 or 4.

## Crashes at boot

Two, both reset the phone about 8 to 10 s in, with nothing in pstore. Found by writing `/dev/kmsg`
to disk as it came, and rebooting until it happened.

- `videogo` oopses in its own thread as it comes up (NULL in `__queue_work`, from
  `videogo_send_delay_work`), about 1 boot in 8: not loaded (`etc/modprobe.d/mobarchy-videogo.conf`).
- `mt6858_mt6369_dev_probe`, the audio machine driver, oopses when modules load in parallel, about
  1 boot in 12: loaded one at a time, as Android does
  (`etc/systemd/system/systemd-modules-load.service.d/`).

With both: 35 boots of 35 clean (2026-11-07).

