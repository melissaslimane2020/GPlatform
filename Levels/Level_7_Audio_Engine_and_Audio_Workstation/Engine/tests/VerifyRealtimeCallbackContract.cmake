if(NOT DEFINED GPLATFORM_AUDIO_ENGINE_SOURCE OR NOT DEFINED GPLATFORM_AUDIO_DSP_HEADER
        OR NOT DEFINED GPLATFORM_AUDIO_DIAGNOSTICS_SOURCE OR NOT DEFINED GPLATFORM_AUDIO_COMMAND_QUEUE_HEADER)
    message(FATAL_ERROR "Realtime callback contract test requires all source paths.")
endif()

foreach(_path IN ITEMS
        "${GPLATFORM_AUDIO_ENGINE_SOURCE}"
        "${GPLATFORM_AUDIO_DSP_HEADER}"
        "${GPLATFORM_AUDIO_DIAGNOSTICS_SOURCE}"
        "${GPLATFORM_AUDIO_COMMAND_QUEUE_HEADER}")
    if(NOT EXISTS "${_path}")
        message(FATAL_ERROR "Realtime callback contract source is missing: ${_path}")
    endif()
endforeach()

file(READ "${GPLATFORM_AUDIO_ENGINE_SOURCE}" _engine)
file(READ "${GPLATFORM_AUDIO_DSP_HEADER}" _dsp)
file(READ "${GPLATFORM_AUDIO_DIAGNOSTICS_SOURCE}" _diagnostics)
file(READ "${GPLATFORM_AUDIO_COMMAND_QUEUE_HEADER}" _queue)

function(extract_block source_variable begin_marker end_marker output_name)
    set(_source "${${source_variable}}")
    string(FIND "${_source}" "${begin_marker}" _begin)
    if(_begin LESS 0)
        message(FATAL_ERROR "Realtime callback marker not found: ${begin_marker}")
    endif()
    string(SUBSTRING "${_source}" ${_begin} -1 _tail)
    string(FIND "${_tail}" "${end_marker}" _end)
    if(_end LESS 0)
        message(FATAL_ERROR "Realtime callback end marker not found: ${end_marker}")
    endif()
    string(SUBSTRING "${_tail}" 0 ${_end} _block)
    set(${output_name} "${_block}" PARENT_SCOPE)
endfunction()

function(check_realtime_callback callback_name callback_body_variable)
    set(_callback_body "${${callback_body_variable}}")
    if(NOT _callback_body MATCHES "noexcept")
        message(FATAL_ERROR "${callback_name} must be noexcept.")
    endif()
    if(_callback_body MATCHES "(^|[^A-Za-z0-9_])(while|try|throw|new|delete|malloc|calloc|realloc|free|fopen|fread|fwrite|open|read|write|fseek|printf|fprintf)([^A-Za-z0-9_]|$)|std::(mutex|scoped_lock|unique_lock|lock_guard|condition_variable|semaphore|string|vector|map|unordered_map|function|shared_ptr|unique_ptr|make_unique|make_shared|filesystem|fstream|ifstream|ofstream)|thread_local|pthread_setname_np|pthread_mutex|pthread_cond_wait|ATrace_|OutputDebugString|__android_log_print|ma_log_post|CreateFile|ReadFile|WriteFile|ma_decoder_init_file|ma_sound_init_from_file|(sleep|yield|wait)[ \t]*\\(|WaitForSingleObject|sem_wait)")
        message(FATAL_ERROR "${callback_name} contains a forbidden real-time operation.")
    endif()
endfunction()

extract_block(_engine "static void AudioTimelineSourceProcess" "static const ma_node_vtable gAudioTimelineSourceVtable" _timeline_callback)
extract_block(_engine "static void AudioBusDspProcess" "static_assert(noexcept(AudioTimelineSourceProcess" _dsp_callback)
extract_block(_engine "static void AudioEngineOutputDataCallback" "static void AudioEngineOutputNotificationCallback" _device_callback)
extract_block(_engine "static void AudioEngineOutputNotificationCallback" "// The mixer graph" _notification_callback)

check_realtime_callback("AudioTimelineSourceProcess" _timeline_callback)
check_realtime_callback("AudioBusDspProcess" _dsp_callback)
check_realtime_callback("AudioEngineOutputDataCallback" _device_callback)
check_realtime_callback("AudioEngineOutputNotificationCallback" _notification_callback)

# These helpers are called transitively from the callback graph. Their work
# must remain bounded even when producers contend or the DSP peak deque is full.
if("${_dsp}" MATCHES "(^|[^A-Za-z0-9_])while[ \t\r\n]*\\(")
    message(FATAL_ERROR "AudioDspChain contains an unbounded while loop.")
endif()
if("${_diagnostics}" MATCHES "(^|[^A-Za-z0-9_])while[ \t\r\n]*\\(")
    message(FATAL_ERROR "AudioQualityDiagnostics contains an unbounded while loop.")
endif()
if(NOT "${_queue}" MATCHES "attempt[ \t]*<[ \t]*MaxProducerAttempts")
    message(FATAL_ERROR "Audio command producer retries are not explicitly bounded.")
endif()
if(NOT "${_engine}" MATCHES "processed[ \t]*<[ \t]*processingLimit")
    message(FATAL_ERROR "Audio callback command consumption is not explicitly bounded.")
endif()

if(NOT "${_engine}" MATCHES "\\(std::min\\)\\(frameCount, state->maxCallbackFrames\\)" OR
        NOT "${_engine}" MATCHES "periodSizeInFrames = state.maxCallbackFrames")
    message(FATAL_ERROR "Native audio callback frame processing is not capped by maxCallbackFrames.")
endif()
if(NOT "${_engine}" MATCHES "config.maxCallbackFrames < 64" OR
        NOT "${_engine}" MATCHES "config.maxCallbackFrames > 8192")
    message(FATAL_ERROR "Audio callback frame limit is not validated against the supported range.")
endif()
if(NOT "${_engine}" MATCHES "chain.EffectCount\\(\\) < m_state->maxEffectsPerBus" OR
        NOT "${_engine}" MATCHES "config.maxEffectsPerBus > AudioDspChain::MaxEffects")
    message(FATAL_ERROR "Per-bus effect count is not constrained by the configured and hard limits.")
endif()
if(NOT "${_engine}" MATCHES "config.channels > 8" OR
        NOT "${_engine}" MATCHES "config.maxVoices > 4096")
    message(FATAL_ERROR "Audio channel or voice admission limits are missing.")
endif()
if(NOT "${_dsp}" MATCHES "MaxEffects = 8" OR NOT "${_dsp}" MATCHES "MaxChannels = 8")
    message(FATAL_ERROR "Audio DSP hard effect/channel limits are missing.")
endif()

extract_block(_engine "bool AudioEngine::WriteTimelinePcmFrames" "AudioPcmBufferStats AudioEngine::GetTimelinePcmBufferStats" _timeline_writer)
if("${_timeline_writer}" MATCHES "scoped_lock|lock_guard|unique_lock|std::mutex|while[ \\t\\r\\n]*\\(|yield[ \\t]*\\(")
    message(FATAL_ERROR "Timeline PCM producer must not lock, wait, or retry without a bound.")
endif()
if(NOT "${_timeline_writer}" MATCHES "acceptingTimelinePcmWrites" OR
        NOT "${_timeline_writer}" MATCHES "timelinePcmWriterActive" OR
        NOT "${_timeline_writer}" MATCHES "memory_order_release" OR
        NOT "${_timeline_writer}" MATCHES "memory_order_acquire")
    message(FATAL_ERROR "Timeline PCM producer admission/SPSC publication contract is missing.")
endif()

# Callback user-context lifetime is guarded by one packed admission/count state.
# A separate reader counter can report zero just before a newly-starting callback
# increments it, allowing the control thread to reclaim the old context too early.
extract_block(_engine "static void AudioTimelineSourceProcess" "static const ma_node_vtable gAudioTimelineSourceVtable" _timeline_lifetime_callback)
extract_block(_engine "static bool TryEnterTimelineSourceCallback" "static void AudioTimelineSourceProcess" _timeline_admission)
extract_block(_engine "static void CloseTimelineSourceCallbacks" "static void OpenTimelineSourceCallbacks" _timeline_close)
extract_block(_engine "static void OpenTimelineSourceCallbacks" "static void AudioTimelineSourceProcess" _timeline_open)
extract_block(_engine "bool AudioEngine::SetTimelinePcmCallback" "bool AudioEngine::WriteTimelinePcmFrames" _timeline_callback_replacement)
extract_block(_engine "void Shutdown() noexcept {" "~AudioEngineState()" _engine_shutdown_lifetime)

if(NOT "${_timeline_lifetime_callback}" MATCHES "TryEnterTimelineSourceCallback" OR
        NOT "${_timeline_lifetime_callback}" MATCHES "LeaveTimelineSourceCallback" OR
        NOT "${_timeline_lifetime_callback}" MATCHES "std::memset")
    message(FATAL_ERROR "Timeline callback does not reject closed admission safely and release its reader lease.")
endif()
string(FIND "${_timeline_lifetime_callback}" "TryEnterTimelineSourceCallback" _gate_position)
string(FIND "${_timeline_lifetime_callback}" "mixFrames.fetch_add" _mix_position)
string(FIND "${_timeline_lifetime_callback}" "callback.load" _callback_position)
if(_gate_position LESS 0 OR _mix_position LESS 0 OR _callback_position LESS 0 OR
        NOT _gate_position LESS _mix_position OR NOT _gate_position LESS _callback_position)
    message(FATAL_ERROR "Timeline callback reads context-bearing state before acquiring its lifetime lease.")
endif()
if(NOT "${_timeline_admission}" MATCHES "compare_exchange_weak" OR
        NOT "${_timeline_admission}" MATCHES "CallbackReadersClosed" OR
        NOT "${_timeline_admission}" MATCHES "CallbackReaderCountMask")
    message(FATAL_ERROR "Timeline callback admission is not atomically closed against new readers.")
endif()
if(NOT "${_timeline_close}" MATCHES "fetch_or" OR
        NOT "${_timeline_close}" MATCHES "CallbackReaderCountMask" OR
        NOT "${_timeline_close}" MATCHES "yield")
    message(FATAL_ERROR "Timeline callback retirement does not close admission and drain admitted readers.")
endif()
if(NOT "${_timeline_callback_replacement}" MATCHES "CloseTimelineSourceCallbacks" OR
        NOT "${_timeline_callback_replacement}" MATCHES "source.context.store" OR
        NOT "${_timeline_callback_replacement}" MATCHES "source.callback.store" OR
        NOT "${_timeline_callback_replacement}" MATCHES "OpenTimelineSourceCallbacks")
    message(FATAL_ERROR "Replacing a timeline callback does not retire readers before publishing its new context.")
endif()
string(FIND "${_engine_shutdown_lifetime}" "CloseTimelineSourceCallbacks" _shutdown_gate_position)
string(FIND "${_engine_shutdown_lifetime}" "DestroyOutputDevice" _shutdown_device_position)
string(FIND "${_engine_shutdown_lifetime}" "ma_node_uninit" _shutdown_node_position)
if(_shutdown_gate_position LESS 0 OR _shutdown_device_position LESS 0 OR
        _shutdown_node_position LESS 0 OR
        NOT _shutdown_gate_position LESS _shutdown_device_position OR
        NOT _shutdown_device_position LESS _shutdown_node_position)
    message(FATAL_ERROR "Engine shutdown does not close callback admission, stop/join the device, then uninitialize the graph node.")
endif()

extract_block(_engine "bool AudioEngine::Initialize" "void AudioEngine::Shutdown" _engine_initialize_lifetime)
if(NOT "${_engine_initialize_lifetime}" MATCHES "lifecycleMutex" OR
        NOT "${_engine_initialize_lifetime}" MATCHES "m_state->mutex")
    message(FATAL_ERROR "Audio initialization is not serialized against concurrent shutdown/reinitialization.")
endif()
string(FIND "${_engine_initialize_lifetime}" "m_state->lifecycleMutex" _initialize_lifecycle_lock)
string(FIND "${_engine_initialize_lifetime}" "m_state->mutex" _initialize_control_lock)
if(NOT _initialize_lifecycle_lock LESS _initialize_control_lock)
    message(FATAL_ERROR "Audio initialization must acquire the lifecycle mutex before the control mutex.")
endif()
string(FIND "${_engine_shutdown_lifetime}" "lifecycleMutex" _shutdown_lifecycle_lock)
string(FIND "${_engine_shutdown_lifetime}" "deviceRecoveryMonitor.Stop" _shutdown_monitor_stop)
string(FIND "${_engine_shutdown_lifetime}" "std::scoped_lock lock(mutex)" _shutdown_control_lock)
if(_shutdown_lifecycle_lock LESS 0 OR _shutdown_monitor_stop LESS 0 OR
        _shutdown_control_lock LESS 0 OR
        NOT _shutdown_lifecycle_lock LESS _shutdown_monitor_stop OR
        NOT _shutdown_monitor_stop LESS _shutdown_control_lock)
    message(FATAL_ERROR "Shutdown must serialize lifecycle transitions and stop/join recovery before taking the worker's control mutex.")
endif()

message(STATUS "Audio real-time callback and bounded handoff contract verified.")
