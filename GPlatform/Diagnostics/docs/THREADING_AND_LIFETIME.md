# Threading and lifetime
Logger owns one worker thread. Start creates it; Stop requests drain and joins it. Producers synchronize through a mutex and condition variables. Sink writes are serialized by the worker. Do not call Flush recursively from a sink callback. The host must serialize DiagnosticsService shutdown against use of returned logger references.
