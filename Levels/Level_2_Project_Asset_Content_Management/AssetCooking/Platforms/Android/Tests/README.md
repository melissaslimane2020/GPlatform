# Android Export Tests

Host-side tests are registered with CTest when Python 3.10 or newer is available. They use only the Python standard library and do not require Android Studio, SDK/NDK or a device.

The contract suite covers export manifest composition, Gradle project generation, asset hashes/dependency closure, path safety, ABI/renderer compatibility, toolchain discovery, Wrapper invocation, artifact inspection primitives and Android diagnostics template invariants.

Device tests remain separate and must explicitly report NOT RUN when no configured device exists. A static template contract test does not prove Android Gradle compilation, LLDB attach, native crash symbolication, renderer/audio telemetry or a real-device performance result.
