# 0059: NRK Radio, and a radio card on the board

- Status: in use (2026-12-07): "worked just great"
- Date: 2026-12-07

## Context

The owner listens to NRK's radio, mostly NRK Nyheter, and wants it on the home screen of the
wide screen (the inside of the fold): what is on, play, and the other channels a tap away.
NRK's channels are live streams (HLS with AAC) behind NRK's own API (`psapi.nrk.no`: a
channel's manifest gives the stream, its "live elements" what is on now), which GStreamer on
the phone plays (hlsdemux2, fdkaacdec).

## Decision

**A store app, `mobarchy-radio` (os/radio), that is an MPRIS player**, and **a radio card in
the shell for any MPRIS player with playlists**.

- **The player** (`/usr/lib/mobarchy-radio/mobarchy-radio`, a user service D-Bus starts when
  asked for: `org.mpris.MediaPlayer2.mobarchy_radio`): GStreamer's playbin on the channel's
  stream, fetched anew at each start (live: pause is stop, play is live again). Being an MPRIS
  player, it is in "Now playing", on the lock screen and in a car (the shell is the car's
  AVRCP player) with no more to it; Next and Previous go to the next channel (a car's
  buttons). The channels are its playlists (`org.mpris.MediaPlayer2.Playlists`); what is on
  (the live element "Present": a programme, or a song and its artist) its metadata, read each
  30 s while it plays. The channel last played is kept (`~/.local/state/mobarchy/radio.json`),
  NRK Nyheter at first. Idle for 30 minutes, it goes.
- **The card** (`RadioCard`, `PlaylistPlayer`): for a player's bus name, what is on, play and
  pause, and its playlists as buttons (a tap plays that one). Shown when the player is
  installed (D-Bus can start it: its playlists are asked for, which starts it); on the board's
  defaults for wide screens (`"screens": "wide"`). Nothing in it is NRK's: another radio with
  playlists would be the same card.
- NRK's, not a general internet radio: Shortwave is in the store for that. NRK is the
  owner's, so it is a store app (not in the image), as ZeroTier (ADR 0054).

## Consequences

- The channels are a list in the player (their ids at NRK). A channel NRK renames stops
  playing until the list is changed.
- Regional channels (P1's districts) are not in it yet.
