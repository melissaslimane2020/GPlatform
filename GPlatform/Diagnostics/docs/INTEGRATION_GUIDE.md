# Integration guide
Link GPlatform::Diagnostics and include Diagnostics.hpp. Initialize during host startup; stop before destroying host services. The adapters expose instrumentation functions without requiring engine headers. Call adapters only where the measurement is meaningful; use counters for events and histograms for timings.
