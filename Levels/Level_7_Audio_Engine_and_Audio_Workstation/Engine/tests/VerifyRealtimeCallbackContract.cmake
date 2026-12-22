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

function(extract_block source begin_marker end_marker output_name)
    string(FIND "${source}" "${begin_marker}" _begin)
    if(_begin LESS 0)
        message(FATAL_ERROR "Realtime callback marker not found: ${begin_marker}")
    endif()
    string(SUBSTRING "${source}" ${_begin} -1 _tail)
    string(FIND "${_tail}" "${end_marker}" _end)
    if(_end LESS 0)
        message(FATAL_ERROR "Realtime callback end marker not found: ${end_marker}")
    endif()
    string(SUBSTRING "${_tail}" 0 ${_end} _block)
    set(${output_name} "${_block}" PARENT_SCOPE)
endfunction()

function(check_realtime_callback callback_name callback_body)
    if(NOT "${callback_body}" MATCHES "noexcept")
        message(FATAL_ERROR "${callback_name} must be noexcept.")
    endif()
    if("${callback_body}" MATCHES "(^|[^A-Za-z0-9_])(while|try|throw|new|delete|malloc|calloc|realloc|free|fopen|fread|fwrite|open|read|write|fseek|printf|fprintf)([^A-Za-z0-9_]|$)|std::(mutex|scoped_lock|unique_lock|lock_guard|condition_variable|semaphore|string|vector|map|unordered_map|function|shared_ptr|unique_ptr|make_unique|make_shared|filesystem|fstream|ifstream|ofstream)|thread_local|pthread_setname_np|pthread_mutex|pthread_cond_wait|ATrace_|OutputDebugString|__android_log_print|ma_log_post|CreateFile|ReadFile|WriteFile|ma_decoder_init_file|ma_sound_init_from_file|(sleep|yield|wait)[ \t]*\\(|WaitForSingleObject|sem_wait)")
        message(FATAL_ERROR "${callback_name} contains a forbidden real-time operation.")
    endif()
endfunction()

extract_block("${_engine}" "static void AudioTimelineSourceProcess" "static const ma_node_vtable gAudioTimelineSourceVtable" _timeline_callback)
extract_block("${_engine}" "static void AudioBusDspProcess" "static_assert(noexcept(AudioTimelineSourceProcess" _dsp_callback)
extract_block("${_engine}" "static void AudioEngineOutputDataCallback" "static void AudioEngineOutputNotificationCallback" _device_callback)
extract_block("${_engine}" "static void AudioEngineOutputNotificationCallback" "// The mixer graph" _notification_callback)

check_realtime_callback("AudioTimelineSourceProcess" "${_timeline_callback}")
check_realtime_callback("AudioBusDspProcess" "${_dsp_callback}")
check_realtime_callback("AudioEngineOutputDataCallback" "${_device_callback}")
check_realtime_callback("AudioEngineOutputNotificationCallback" "${_notification_callback}")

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

extract_block("${_engine}" "bool AudioEngine::WriteTimelinePcmFrames" "AudioPcmBufferStats AudioEngine::GetTimelinePcmBufferStats" _timeline_writer)
if("${_timeline_writer}" MATCHES "scoped_lock|lock_guard|unique_lock|std::mutex|while[ \\t\\r\\n]*\\(|yield[ \\t]*\\(")
    message(FATAL_ERROR "Timeline PCM producer must not lock, wait, or retry without a bound.")
endif()
if(NOT "${_timeline_writer}" MATCHES "acceptingTimelinePcmWrites" OR
        NOT "${_timeline_writer}" MATCHES "timelinePcmWriterActive" OR
        NOT "${_timeline_writer}" MATCHES "memory_order_release" OR
        NOT "${_timeline_writer}" MATCHES "memory_order_acquire")
    message(FATAL_ERROR "Timeline PCM producer admission/SPSC publication contract is missing.")
endif()

message(STATUS "Audio real-time callback and bounded handoff contract verified.")
