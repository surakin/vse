# Future project: video playback

**Not scheduled, not a phase** (the user, 2026-12-25: "add it to the roadmap but not in this phase").

The engine plays no video: there is no video asset type and no decoder. A project would add playback to the engine (cutscenes, screens inside the world) and then a video player applet in the editor.

To be settled when it is scheduled:

- **The codec:** a vendored decoder library (as for Vorbis; VP9 and AV1 are candidates) or each operating system's own decoder. Writing one is not planned. A vendored library is an exception to the third-party rule and needs its own entry in `PLAN.md`.
- **The pipeline:** a container, minting, streaming, audio kept in step with the picture, and decoded frames as textures.
- **The editor:** the media applet of the editor project (the audio asset player) is where a video player would slot in.
