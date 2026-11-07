-- jp2601's panel. Hyprland wants a whole number of logical pixels both ways: with 1032x2272
-- that is 2 or 8/3, and 8/3 leaves too little width for the shell.
hl.monitor({ output = "DSI-1", mode = "preferred", position = "0x0", scale = 2 })
