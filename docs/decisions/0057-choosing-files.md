# 0057: Choosing files is the shell's, for every app

- Status: accepted (2026-11-11)
- Date: 2026-11-11

## Context

Attaching a file in an app (a web app's upload, say) brought up GTK's file chooser, through
the desktop portal: a desktop's dialog, folders first. The owner mostly attaches pictures
(a screenshot just taken), which meant finding them by name in folders, and one at a time.
He asked to choose between the files and the Photos app, and to take several.

## Decision

- **The portal's file chooser is the shell's**: `org.freedesktop.impl.portal.FileChooser`
  on `org.freedesktop.impl.portal.desktop.mobarchy` (os/shell/src/filechooser.cpp,
  `mobarchy.portal`, preferred for that interface in hyprland-portals.conf). Every app that
  asks the portal gets it, of whatever toolkit; the rest of the portal stays GTK's.
- **One sheet, two ways in** (os/shell/qml/FilePicker.qml): the pictures as the Photos app
  has them (PhotoLibrary: newest first, the albums, videos by their thumbnails), and the
  folders (the places, the way up, files with their date, pictures shown as themselves).
  It opens on the pictures; on the folders when a place to save, a folder, or a kind of file
  that is no picture is asked for.
- **A tap chooses.** Where the app takes several, taps mark them and "Velg (n)" hands them
  over. Saving shows the name and "Lagre her" for the folder in view.
- **Bifrost asks the portal itself** when a page wants files (os/browser/src/fileportal.cpp,
  WebEngineView's fileDialogRequested): QtWebEngine's own dialog is Qt's, not the portal's.
  Saving from a page, and a portal that can't be asked, are left to Qt's dialog.

## Consequences

- With no shell running the portal has no file chooser for an app (GTK's is no longer the
  one asked): the shell is the session.
- Not built: typing another name when saving, making a folder, choosing among the app's
  filters when it gives several, searching.
- Seen in the simulator: asked directly and through the portal; several pictures chosen,
  a file from a folder, a save, a cancel; a page's `<input type=file multiple>` in Bifrost
  got the two pictures chosen. Not yet on the phone, and not from a GTK or Electron app.
