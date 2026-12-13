# GPlatform Creator Studio — Phase 2

## Implemented in this milestone

- WASAPI shared-mode system-audio loopback capture from the default render endpoint.
- WASAPI microphone capture with active input-device enumeration and selection.
- Independent AAC audio tracks for system audio and microphone, muxed into the same MP4 file as the H.264 video stream.
- Fixed 48 kHz, stereo, 32-bit float capture format; Windows shared-mode audio conversion is requested for endpoint formats.
- Audio packet timestamps are derived from WASAPI QPC timestamps and translated to the recording session's 100 ns timeline.
- Audio capture is pumped by the recorder worker and written through the same Media Foundation Sink Writer as video.
- Audio capture controls are exposed in Creator Studio and disabled while recording.

## Current capture architecture and limitations

Video capture still uses the existing primary-display GDI path. GPU Desktop Duplication / Windows Graphics Capture, monitor/window/region selection, and hardware texture handoff are not included in this phase commit. Audio tracks are separate (not automatically mixed); users can balance them in a downstream editor. Audio-device hot-plug recovery and long-duration drift correction are not yet implemented. Sustained frame rate, A/V sync accuracy, AAC encoder support and actual MP4 playback require validation on Windows hardware.

## Next engineering milestone

Implement DXGI Desktop Duplication with a D3D11 staging/encoder path, selectable monitors and capture regions, then add device-change recovery, audio drift measurement/correction and automated capture tests.
