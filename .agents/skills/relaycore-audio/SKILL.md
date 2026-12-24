---
name: relaycore-audio
description: Design or debug RelayCore in-game sound cues, footsteps, spatial loops, ambience zones, gain, fades and miniaudio playback lifetime. Use for runtime audio behavior and mix checks.
---

# Trace a sound through the facility

Pick a reproducible event and a listening position. Identify the expected source, onset, duration, distance and competing sounds. Separate a missing gameplay event, a missing staged asset and an inaudible mix.

- **Event.** Trace the actual action to the cue, configured path, source position and gain in [game feedback](../../../src/relaygame/game_world_runtime_feedback.cpp). Count triggers for one action and rapid repeats. For footsteps compare grounded displacement and support material on either side of a surface seam. Check [player experience](../../../tests/player_experience_tests.cpp) for blocked, airborne and landing cases.
- **Ambience.** Inspect [zone selection](../../../src/relaygame/world_audio_zones.cpp). Cross an overlap in both directions and stop in it. Higher priority wins and the current zone survives a tie. Check fallback outside zones, re-entry during fade and changes in gain without unintended loop restarts. Use [zone cases](../../../tests/world_audio_zones_tests.cpp).
- **Playback.** Follow the source and listener through the [audio backend](../../../src/relaycore/audio/audio_system.cpp). Distinguish overlapping one-shots, exclusive channels and persistent loops. Check transition, shutdown and restoration for leaked voices or a missing loop. Gameplay must remain usable with [disabled audio](../../../tests/audio_system_tests.cpp).

For a mix change, compare the same route at unchanged volume. Check whether a warning remains distinguishable during a shot or machinery burst and whether the source direction follows a turn. Report measured levels only with capture conditions. For device lifetime use [relaycore.audio_lifetime](../../../tests/audio_lifetime_tests.cpp). Exit 77 is a skip. A passing event or lifetime test cannot establish audibility.

[Adapted sources](../GAMEDEV_SOURCES.md#relaycore-audio)
