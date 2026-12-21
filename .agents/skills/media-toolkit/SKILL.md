---
name: media-toolkit
description: Edit or analyze audio sources and gameplay recordings, including clips, captions and frame extraction.
---

# Audio and video

Preserve the original and identify the source time range. For a review, inspect the supplied recording directly when available. Locate important events by timestamp and revisit short segments for motion, sound cues and synchronization. If only frames or a transcript are accessible, limit conclusions to what they show. Edited clips cannot establish uninterrupted play or measured frame times.

## Process the requested output

Use a separate output path. For scratch work create an ignored task directory under `build/`. Inspect the chosen script's `--help` in this skill's `scripts/` directory. Use the [Windows guide](references/windows.md) for FFmpeg and isolated Python dependencies. Keep authoring packages outside vcpkg.

- Audio tools include `audio_analyzer.py`, `audio_converter.py`, `audio_normalizer.py`, `audio_trimmer.py`, `podcast_splitter.py` and `sfx_generator.py`.
- Video tools include `video_metadata_inspector.py`, `video_clipper.py`, `video_captioner.py`, `video_thumbnail_extractor.py`, `thumbnail_gen.py`, `gif_workshop.py` and `timelapse_creator.py`.

Avoid unnecessary re-encoding. Verify the requested clip boundaries, duration, streams, codec, dimensions and size limits. Review heuristic captions and frame choices against the source. Listen to or view the result and disclose unavailable checks.

## Game sound

Derive encoding, channels, rate, gain and duration from the adjacent README, generator and consumer. [Player samples](../../../assets/audio/player/README.md) describe one sound family. Keep relative levels and audible roles intact. Peak/RMS normalization cannot establish LUFS. Inspect generated tones in context.

Use [asset delivery](../relaycore-assets/SKILL.md) when adopting a sound and verify the affected consumer. Playback or event changes belong to `AudioSystem` and the game owner. See [tool provenance](../MEDIA_SVG_SOURCES.md) for supported versions.
