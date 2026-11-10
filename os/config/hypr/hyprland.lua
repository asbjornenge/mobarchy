-- Mobarchy default Hyprland config, for Hyprland 0.57 and later (which read Lua; hyprland.conf
-- beside it is the same for older ones). Shared by every device; what is the device's comes
-- from /etc/mobarchy/hyprland-device.lua.

local function optional(path)
    local file = io.open(path, "r")
    if file then
        file:close()
        dofile(path)
    end
end
local home = os.getenv("HOME")

optional("/etc/mobarchy/hyprland-device.lua")

hl.env("XCURSOR_SIZE", "24")

hl.config({
    general = {
        gaps_in = 0,
        gaps_out = 0,
        border_size = 0,
    },
    decoration = {
        rounding = 0,
        shadow = { enabled = false },
        -- No blur: it is worked out again for every frame drawn over it (the app switcher
        -- blurs a picture of the screen itself, once).
        blur = { enabled = false },
    },
    animations = { enabled = true },
    misc = {
        -- Phone-style windows: a new window takes over the maximized state (instead of
        -- tiling next to the old one), and closing one keeps the next maximized.
        on_focus_under_fullscreen = 1,
        exit_window_retains_fullscreen = true,
        -- An app that asks to be shown gets the screen: a link opening in the running
        -- browser (a login page from the agent) brings it to the front.
        focus_on_activate = true,
        disable_hyprland_logo = true,
        -- Apps out of sight are frozen (ADR 0051): they don't answer, and that is as it should be
        enable_anr_dialog = false,
        disable_splash_rendering = true,
        force_default_wallpaper = 0,
    },
    cursor = {
        no_hardware_cursors = true,
        hide_on_touch = true,
        inactive_timeout = 1,
    },
    input = {
        kb_layout = "us",
        touchdevice = { enabled = true },
    },
    -- No update-news or donation dialogs: the image decides the Hyprland version.
    ecosystem = {
        no_update_news = true,
        no_donation_nag = true,
    },
})

-- Phone-style: one app per screen. Every new window opens on its own (empty) workspace,
-- so it always fills the screen, whatever tiling or reloads do; the bar switches to the
-- most recent window when one closes. maximize also lets single windows ignore gaps.
hl.window_rule({
    name = "one-app-per-screen",
    match = { class = ".*" },
    workspace = "empty",
    maximize = true,
})

-- Phone-style: windows, workspaces and layers come and go at once (no animations), but a
-- panel coming on (the screen woken: fadeDpms) or in (a fold: monitorAdded) fades in rather
-- than showing its first, half-drawn frames.
hl.animation({ leaf = "global", enabled = false })
hl.animation({ leaf = "fadeDpms", enabled = true, speed = 3, bezier = "default" })
hl.animation({ leaf = "monitorAdded", enabled = true, speed = 3, bezier = "default" })

local function bus(object, interface, method)
    return hl.dsp.exec_cmd("busctl --user call org.mobarchy.Shell /org/mobarchy/" .. object ..
        " org.mobarchy." .. interface .. " " .. method)
end
hl.bind("SUPER + Return", hl.dsp.exec_cmd("foot"))
hl.bind("SUPER + Q", hl.dsp.window.close())
-- ⌘+Tab (Super+Tab): the open apps, one chosen at a time while ⌘ is held (⇧ goes back); ⌘
-- let go goes to it, Escape doesn't (the shell's switcher: it has the keyboard meanwhile,
-- and sees ⌘ let go itself)
hl.bind("SUPER + Tab", bus("Switcher", "Switcher", "Next"))
hl.bind("SUPER + SHIFT + Tab", bus("Switcher", "Switcher", "Previous"))
-- ⌘+← / ⌘+→ (Super), on home: its pages, the notifications to the left of the widgets, the
-- apps to the right. (Not Alt or Ctrl: apps go back and forward, and move by word, with those.)
hl.bind("SUPER + left", bus("Home", "Home", "Left"))
hl.bind("SUPER + right", bus("Home", "Home", "Right"))
-- ⌘+↓: home, its widgets
hl.bind("SUPER + down", bus("Home", "Home", "Home"))
-- ⌘+Space: the emoji, searched from a hardware keyboard
hl.bind("SUPER + space", bus("Keyboard", "Keyboard", "emojiSearch"))

-- Hand the session environment to the systemd user manager, then (re)start the Mobarchy
-- services. restart, not start: the user manager outlives a compositor restart, and a
-- service still running from the previous session would talk to a dead instance. One at a time:
-- a service that can't start (a device still being brought up) doesn't take the shell with it.
hl.on("hyprland.start", function()
    hl.exec_cmd("systemctl --user import-environment WAYLAND_DISPLAY HYPRLAND_INSTANCE_SIGNATURE XDG_CURRENT_DESKTOP; for s in mobarchy-keyring mobarchy-mcp mobarchy-shell; do systemctl --user restart $s; done")
end)

-- The owner's own settings: last, so they win. The image starts without the file.
optional(home .. "/.config/hypr/local.lua")
