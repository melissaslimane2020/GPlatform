# Android Audio Backend (Level 7)

Platform backend for Level 7's existing audio engine contracts. It owns Android audio device/context integration, output stream lifecycle, sample-rate/channel negotiation, latency reporting, underrun handling, and safe shutdown.

The backend must not duplicate the audio mixer, DSP graph, asset registry, or gameplay audio policy. It must report actual device capabilities and recover cleanly from focus/device changes. Audio callback paths must remain bounded and avoid blocking I/O, allocation, or synchronous logging.

This README reserves the correct ownership boundary; it does not claim a production Android audio backend is implemented.
