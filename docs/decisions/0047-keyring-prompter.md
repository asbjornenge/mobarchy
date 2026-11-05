# 0047: The keyring's prompts are the shell's

- Status: accepted (2026-11-05)
- Date: 2026-11-05

## Context

gnome-keyring-daemon asks for a password through a "system prompter" on the session bus,
`org.gnome.keyring.SystemPrompter`. By default D-Bus starts GCR's `gcr-prompter` for it, a
GNOME dialog in a window of its own, nothing like the rest of Mobarchy. The owner got one out of the blue on 2026-11-05:
the daemon crashed, came back locked, and a background sync asked it for a login.

## Decision

- **The shell is the system prompter** (`KeyringPrompter`, `KeyringSheet.qml`). It takes the
  bus name at start, so D-Bus never activates `gcr-prompter`. With no shell running,
  `gcr-prompter` is still what comes up.
- **It speaks GCR's private protocol**, `org.gnome.keyring.internal.Prompter`, as
  `gcr-system-prompter.c`: BeginPrompting, PerformPrompt ("password" or "confirm"),
  StopPrompting, and PromptReady/PromptDone on the client's callback.
- **The secret is encrypted on the bus as GCR does it** (`SecretExchange`, sx-aes-1):
  Diffie-Hellman in RFC 3526's 1536-bit group, HKDF-SHA256, AES-128-CBC. libcrypto (OpenSSL)
  does the arithmetic.
- **The sheet is the PIN pad.** The keyring's password is the phone's PIN (ADR 0013). A wrong
  one shakes the pad and shows the daemon's warning.
- **Not over the lock screen:** a prompt waits for the unlock. Unlocking with the PIN unlocks
  the keyring too (pam_gnome_keyring), so a prompt for it is then dropped as out of date (its
  caller gets a dismissal).
- **Background work doesn't ask.** `mobarchy-accounts` waits while the keyring is locked, and
  no answer from the keyring counts as locked.

## Consequences

- The protocol is GCR's internal one ("can change between releases"): a change in GCR shows
  as a prompt that fails, and needs following here.
- A keyring with a password that isn't a number can't be typed on the pad. Mobarchy's own
  keyring follows the PIN, so this only meets a keyring made some other way.
- A new keyring's password ("password-new") is asked once, on the same pad, not twice.
- Any program in the session can ask the shell to show this sheet, as it could with
  `gcr-prompter`: the sheet says what the daemon or that program sent it.
