#include "GPlatform/Editor/CreatorStudioWindow.hpp"
#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeChangeDispatcher.hpp"
#include "GPlatform/Creator/ScreenRecorder.hpp"
#include <commdlg.h>
#include <commctrl.h>
#include <algorithm>
#include <filesystem>
#include <iterator>
#include <string>
#include <utility>
namespace GPlatform::Editor
{
namespace
{
    constexpr wchar_t WindowClassName[] = L"GPlatform.CreatorStudio.Window";
    constexpr int StartButtonId = 9201, StopButtonId = 9202, FrameRateComboId = 9203;
    constexpr int StatusLabelId = 9204, DetailsLabelId = 9205;
    constexpr int MicrophoneComboId = 9207, SystemAudioCheckId = 9208, MicrophoneCheckId = 9209, DisplayComboId = 9210;
    constexpr int EncoderPreferenceComboId = 9217;
    constexpr int RegionXId = 9211, RegionYId = 9212, RegionWidthId = 9213, RegionHeightId = 9214, RefreshSourcesButtonId = 9215, AudioOutputComboId = 9216;
    constexpr UINT_PTR RefreshTimerId = 9206;
    HWND g_window = nullptr, g_status = nullptr, g_details = nullptr, g_frameRate = nullptr;
    HWND g_encoderPreference = nullptr, g_microphoneCombo = nullptr, g_systemAudioCheck = nullptr, g_microphoneCheck = nullptr, g_displayCombo = nullptr, g_audioOutputCombo = nullptr;
    HWND g_regionX = nullptr, g_regionY = nullptr, g_regionWidth = nullptr, g_regionHeight = nullptr;
    std::vector<Creator::AudioCaptureDevice> g_microphones;
    std::vector<Creator::AudioCaptureDevice> g_audioOutputs;
    std::vector<Creator::DisplayCaptureDevice> g_displays;
    HINSTANCE g_instance = nullptr;
    Creator::ScreenRecorder g_recorder;
    bool g_sourcesInitialized = false;
    std::function<void(const std::filesystem::path&)> g_onRecordingValidated;
    std::filesystem::path g_lastRegisteredOutputPath;
    std::uint64_t g_lastRegisteredFrameCount = 0;
    std::wstring g_sourceWarning;
    void RefreshSources()
    {
        if (!g_displayCombo || !g_microphoneCombo || !g_audioOutputCombo || g_recorder.IsRecording()) return;
        const bool initialEnumeration = !g_sourcesInitialized;
        g_sourceWarning.clear();
        const LRESULT oldDisplayIndex = SendMessageW(g_displayCombo, CB_GETCURSEL, 0, 0);
        const LRESULT oldMicrophoneIndex = SendMessageW(g_microphoneCombo, CB_GETCURSEL, 0, 0);
        const Creator::DisplayCaptureDevice oldDisplay =
            oldDisplayIndex >= 0 && static_cast<std::size_t>(oldDisplayIndex) < g_displays.size()
                ? g_displays[static_cast<std::size_t>(oldDisplayIndex)] : Creator::DisplayCaptureDevice{};
        const Creator::AudioCaptureDevice oldMicrophone =
            oldMicrophoneIndex >= 0 && static_cast<std::size_t>(oldMicrophoneIndex) < g_microphones.size()
                ? g_microphones[static_cast<std::size_t>(oldMicrophoneIndex)] : Creator::AudioCaptureDevice{};
        const LRESULT oldOutputIndex = SendMessageW(g_audioOutputCombo, CB_GETCURSEL, 0, 0);
        const Creator::AudioCaptureDevice oldOutput =
            oldOutputIndex >= 0 && static_cast<std::size_t>(oldOutputIndex) < g_audioOutputs.size()
                ? g_audioOutputs[static_cast<std::size_t>(oldOutputIndex)] : Creator::AudioCaptureDevice{};
        g_displays = Creator::EnumerateDisplayCaptureDevices();
        g_microphones = Creator::EnumerateMicrophoneDevices();
        g_audioOutputs = Creator::EnumerateAudioOutputDevices();
        SendMessageW(g_displayCombo, CB_RESETCONTENT, 0, 0);
        SendMessageW(g_microphoneCombo, CB_RESETCONTENT, 0, 0);
        SendMessageW(g_audioOutputCombo, CB_RESETCONTENT, 0, 0);
        LRESULT selectedDisplay = CB_ERR, selectedMicrophone = CB_ERR, selectedOutput = CB_ERR;
        for (std::size_t i = 0; i < g_displays.size(); ++i)
        {
            const auto& display = g_displays[i];
            const std::wstring label = display.name + L" — " + std::to_wstring(display.width) + L" x " + std::to_wstring(display.height);
            SendMessageW(g_displayCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
            if (display.adapterIndex == oldDisplay.adapterIndex && display.outputIndex == oldDisplay.outputIndex &&
                display.deviceName == oldDisplay.deviceName) selectedDisplay = static_cast<LRESULT>(i);
        }
        for (std::size_t i = 0; i < g_microphones.size(); ++i)
        {
            const auto& microphone = g_microphones[i];
            SendMessageW(g_microphoneCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(microphone.name.c_str()));
            if (!oldMicrophone.id.empty() && microphone.id == oldMicrophone.id)
                selectedMicrophone = static_cast<LRESULT>(i);
        }
        for (std::size_t i = 0; i < g_audioOutputs.size(); ++i)
        {
            const auto& output = g_audioOutputs[i];
            SendMessageW(g_audioOutputCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(output.name.c_str()));
            if (!oldOutput.id.empty() && output.id == oldOutput.id) selectedOutput = static_cast<LRESULT>(i);
        }
        if (selectedOutput == CB_ERR && initialEnumeration && !g_audioOutputs.empty()) selectedOutput = 0;
        if (selectedOutput != CB_ERR) SendMessageW(g_audioOutputCombo, CB_SETCURSEL, selectedOutput, 0);
        else if (g_audioOutputs.empty()) SendMessageW(g_audioOutputCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"No audio output detected"));
        else if (!oldOutput.id.empty()) g_sourceWarning = L"Previously selected audio output is unavailable. Choose an output explicitly.";
        if (selectedDisplay == CB_ERR && initialEnumeration && !g_displays.empty()) selectedDisplay = 0;
        if (selectedMicrophone == CB_ERR && initialEnumeration && !g_microphones.empty()) selectedMicrophone = 0;
        if (selectedDisplay != CB_ERR) SendMessageW(g_displayCombo, CB_SETCURSEL, selectedDisplay, 0);
        else if (g_displays.empty()) SendMessageW(g_displayCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"No display available for capture"));
        else if (!oldDisplay.deviceName.empty()) g_sourceWarning = L"Previously selected display is unavailable. Choose a display explicitly.";
        if (selectedMicrophone != CB_ERR) SendMessageW(g_microphoneCombo, CB_SETCURSEL, selectedMicrophone, 0);
        else if (g_microphones.empty())
        {
            SendMessageW(g_microphoneCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"No microphone detected"));
            SendMessageW(g_microphoneCombo, CB_SETCURSEL, 0, 0);
            SendMessageW(g_microphoneCheck, BM_SETCHECK, BST_UNCHECKED, 0);
        }
        else if (!oldMicrophone.id.empty()) g_sourceWarning = L"Previously selected microphone is unavailable. Choose a microphone explicitly.";
        g_sourcesInitialized = true;
    }
    std::filesystem::path ChooseRecordingPath(HWND owner)
    {
        wchar_t path[MAX_PATH]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = owner;
        dialog.lpstrFilter = L"MP4 Video (*.mp4)\0*.mp4\0All Files (*.*)\0*.*\0\0";
        dialog.lpstrFile = path;
        dialog.nMaxFile = static_cast<DWORD>(std::size(path));
        dialog.lpstrDefExt = L"mp4";
        dialog.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT;
        return GetSaveFileNameW(&dialog) ? std::filesystem::path(path) : std::filesystem::path{};
    }
    void UpdateStatus()
    {
        if (!g_window) return;
        const auto stats = g_recorder.GetStats();
        if (g_status)
        {
            std::wstring state;
            switch (stats.state)
            {
            case Creator::RecordingState::Starting: state = L"Preparing recorder..."; break;
            case Creator::RecordingState::Recording: state = L"RECORDING"; break;
            case Creator::RecordingState::Stopping: state = L"Finalizing MP4..."; break;
            case Creator::RecordingState::Failed: state = L"Recorder error"; break;
            default: state = L"Ready"; break;
            }
            if (!stats.lastError.empty()) state += L" — " + stats.lastError;
            if (!g_sourceWarning.empty()) state += L" — " + g_sourceWarning;
            SetWindowTextW(g_status, state.c_str());
        }
        if (g_details)
        {
            std::wstring details = std::to_wstring(stats.width) + L" x " + std::to_wstring(stats.height) +
                L"  |  " + std::to_wstring(stats.framesPerSecond) + L" FPS  |  Frames: " +
                std::to_wstring(stats.framesWritten);
            if (!stats.videoEncoderName.empty())
                details += L"\r\nH.264 encoder: " + stats.videoEncoderName +
                    (stats.videoEncoderKind == Creator::VideoEncoderKind::Hardware ? L" (hardware verified)" : L" (software verified)");
            else if (stats.state == Creator::RecordingState::Failed)
                details += L"\r\nH.264 encoder: selection/verification failed";
            details += L"\r\nAudio tracks — system loopback: ";
            details += stats.systemAudioCaptured ? L"active" : L"off";
            details += L", microphone: ";
            details += stats.microphoneCaptured ? L"active" : L"off";
            if (stats.mp4Validated && !stats.mp4ValidationSummary.empty()) details += L"\r\n" + stats.mp4ValidationSummary;
            if (!stats.outputPath.empty()) details += L"\r\n" + stats.outputPath.wstring();
            SetWindowTextW(g_details, details.c_str());
        }
        EnableWindow(GetDlgItem(g_window, StartButtonId), g_recorder.IsRecording() ? FALSE : TRUE);
        EnableWindow(GetDlgItem(g_window, StopButtonId), g_recorder.IsRecording() ? TRUE : FALSE);
        EnableWindow(g_frameRate, g_recorder.IsRecording() ? FALSE : TRUE);
        EnableWindow(g_encoderPreference, g_recorder.IsRecording() ? FALSE : TRUE);
        EnableWindow(g_microphoneCombo, g_recorder.IsRecording() ? FALSE : TRUE);
        EnableWindow(g_systemAudioCheck, g_recorder.IsRecording() ? FALSE : TRUE);
        EnableWindow(g_microphoneCheck, g_recorder.IsRecording() ? FALSE : TRUE);
        EnableWindow(g_displayCombo, g_recorder.IsRecording() ? FALSE : TRUE);
        EnableWindow(g_audioOutputCombo, g_recorder.IsRecording() ? FALSE : TRUE);
        EnableWindow(GetDlgItem(g_window, RefreshSourcesButtonId), g_recorder.IsRecording() ? FALSE : TRUE);
        EnableWindow(g_regionX, g_recorder.IsRecording() ? FALSE : TRUE);
        EnableWindow(g_regionY, g_recorder.IsRecording() ? FALSE : TRUE);
        EnableWindow(g_regionWidth, g_recorder.IsRecording() ? FALSE : TRUE);
        EnableWindow(g_regionHeight, g_recorder.IsRecording() ? FALSE : TRUE);
        // Register a recording only after ScreenRecorder has finalized and validated its MP4.
        // UpdateStatus runs on the Creator Studio UI thread, so the callback may safely refresh editor UI.
        if (stats.state == Creator::RecordingState::Idle && stats.mp4Validated &&
            stats.framesWritten > 0 && !stats.outputPath.empty() && g_onRecordingValidated &&
            (stats.outputPath != g_lastRegisteredOutputPath ||
                stats.framesWritten != g_lastRegisteredFrameCount))
        {
            g_lastRegisteredOutputPath = stats.outputPath;
            g_lastRegisteredFrameCount = stats.framesWritten;
            g_onRecordingValidated(stats.outputPath);
        }
    }
    void StartRecording()
    {
        const auto outputPath = ChooseRecordingPath(g_window);
        if (outputPath.empty()) return;
        Creator::ScreenRecordingConfig config;
        config.outputPath = outputPath;
        const LRESULT encoderPreference = SendMessageW(g_encoderPreference, CB_GETCURSEL, 0, 0);
        config.videoEncoderPreference = encoderPreference == 1
            ? Creator::VideoEncoderPreference::HardwareOnly
            : (encoderPreference == 2 ? Creator::VideoEncoderPreference::SoftwareOnly
                : Creator::VideoEncoderPreference::PreferHardware);
        const LRESULT displayIndex = SendMessageW(g_displayCombo, CB_GETCURSEL, 0, 0);
        if (displayIndex < 0 || static_cast<std::size_t>(displayIndex) >= g_displays.size())
        {
            MessageBoxW(g_window, L"Select an available display before recording.", L"GPlatform Creator Studio", MB_OK | MB_ICONWARNING);
            return;
        }
        const auto& display = g_displays[static_cast<std::size_t>(displayIndex)];
        config.adapterIndex = display.adapterIndex;
        config.outputIndex = display.outputIndex;
        config.sourceWidth = display.width;
        config.sourceHeight = display.height;
        config.width = config.sourceWidth & ~1u;
        config.height = config.sourceHeight & ~1u;
        const int regionFields[] = { RegionXId, RegionYId, RegionWidthId, RegionHeightId };
        bool regionRequested = false;
        for (const int fieldId : regionFields)
            regionRequested = regionRequested || GetWindowTextLengthW(GetDlgItem(g_window, fieldId)) > 0;
        if (regionRequested)
        {
            BOOL xValid = FALSE, yValid = FALSE, widthValid = FALSE, heightValid = FALSE;
            const UINT x = GetDlgItemInt(g_window, RegionXId, &xValid, FALSE);
            const UINT y = GetDlgItemInt(g_window, RegionYId, &yValid, FALSE);
            const UINT width = GetDlgItemInt(g_window, RegionWidthId, &widthValid, FALSE);
            const UINT height = GetDlgItemInt(g_window, RegionHeightId, &heightValid, FALSE);
            if (!xValid || !yValid || !widthValid || !heightValid || width < 2 || height < 2)
            {
                MessageBoxW(g_window, L"Enter valid non-negative X/Y coordinates and a region width/height of at least 2 pixels. Leave all four fields empty to capture the full display.",
                    L"GPlatform Creator Studio", MB_OK | MB_ICONWARNING);
                return;
            }
            config.regionX = static_cast<std::int32_t>(x);
            config.regionY = static_cast<std::int32_t>(y);
            config.regionWidth = width;
            config.regionHeight = height;
            config.width = width & ~1u;
            config.height = height & ~1u;
        }
        config.framesPerSecond = SendMessageW(g_frameRate, CB_GETCURSEL, 0, 0) == 1 ? 60u : 30u;
        config.captureSystemAudio = SendMessageW(g_systemAudioCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        config.captureMicrophone = SendMessageW(g_microphoneCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        const LRESULT outputIndex = SendMessageW(g_audioOutputCombo, CB_GETCURSEL, 0, 0);
        if (config.captureSystemAudio &&
            (outputIndex < 0 || static_cast<std::size_t>(outputIndex) >= g_audioOutputs.size()))
        {
            MessageBoxW(g_window, L"Select an available audio output or disable system audio capture.", L"GPlatform Creator Studio", MB_OK | MB_ICONWARNING);
            return;
        }
        if (outputIndex >= 0 && static_cast<std::size_t>(outputIndex) < g_audioOutputs.size())
            config.systemAudioDeviceId = g_audioOutputs[static_cast<std::size_t>(outputIndex)].id;
        const LRESULT microphoneIndex = SendMessageW(g_microphoneCombo, CB_GETCURSEL, 0, 0);
        if (config.captureMicrophone &&
            (microphoneIndex < 0 || static_cast<std::size_t>(microphoneIndex) >= g_microphones.size()))
        {
            MessageBoxW(g_window, L"Select an available microphone or disable microphone capture.", L"GPlatform Creator Studio", MB_OK | MB_ICONWARNING);
            return;
        }
        if (microphoneIndex >= 0 && static_cast<std::size_t>(microphoneIndex) < g_microphones.size())
            config.microphoneDeviceId = g_microphones[static_cast<std::size_t>(microphoneIndex)].id;
        g_lastRegisteredOutputPath.clear();
        g_lastRegisteredFrameCount = 0;
        config.bitrateBitsPerSecond = config.width >= 3840 ? 35'000'000u :
            (config.width >= 2560 ? 22'000'000u : 12'000'000u);
        if (!g_recorder.Start(config))
        {
            UpdateStatus();
            MessageBoxW(g_window, L"The screen recorder could not be started. Check the output path and Media Foundation support.",
                L"GPlatform Creator Studio", MB_OK | MB_ICONERROR);
        }
        else UpdateStatus();
    }
    void StopRecording() { g_recorder.Stop(); UpdateStatus(); }
    void LayoutControls(HWND window)
    {
        RECT client{}; GetClientRect(window, &client);
        const int width = (std::max)(static_cast<int>(client.right - client.left), 480);
        if (g_status) MoveWindow(g_status, 24, 24, width - 48, 36, TRUE);
        if (g_frameRate) MoveWindow(g_frameRate, 24, 82, 120, 280, TRUE);
        if (g_encoderPreference) MoveWindow(g_encoderPreference, 24, 390, 220, 180, TRUE);
        if (g_window)
        {
            MoveWindow(GetDlgItem(window, StartButtonId), 164, 80, 150, 32, TRUE);
            MoveWindow(GetDlgItem(window, StopButtonId), 326, 80, 150, 32, TRUE);
        }
        if (g_details) MoveWindow(g_details, 24, 260, width - 48, 100, TRUE);
        if (g_systemAudioCheck) MoveWindow(g_systemAudioCheck, 24, 132, 190, 28, TRUE);
        if (g_microphoneCheck) MoveWindow(g_microphoneCheck, 230, 132, 150, 28, TRUE);
        if (g_microphoneCombo) MoveWindow(g_microphoneCombo, 390, 128, width - 414, 220, TRUE);
        if (g_audioOutputCombo) MoveWindow(g_audioOutputCombo, 120, 164, width - 144, 220, TRUE);
        if (g_displayCombo) MoveWindow(g_displayCombo, 24, 214, width - 48, 220, TRUE);
        if (g_regionX) MoveWindow(g_regionX, 80, 460, 90, 26, TRUE);
        if (g_regionY) MoveWindow(g_regionY, 230, 460, 90, 26, TRUE);
        if (g_regionWidth) MoveWindow(g_regionWidth, 380, 460, 90, 26, TRUE);
        if (g_regionHeight) MoveWindow(g_regionHeight, 540, 460, 90, 26, TRUE);
    }
    LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_ERASEBKGND:
        {
            RECT client{};
            GetClientRect(window, &client);
            FillRect(reinterpret_cast<HDC>(wParam), &client, ThemeManager::Instance().WindowBrush());
            return TRUE;
        }
        case WM_CTLCOLORMSGBOX:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSCROLLBAR:
        case WM_CTLCOLORSTATIC:
            return reinterpret_cast<LRESULT>(ThemeManager::Instance().HandleColorMessage(message, wParam, lParam));
        case WM_DRAWITEM:
            if (ThemeManager::Instance().DrawButton(reinterpret_cast<const DRAWITEMSTRUCT*>(lParam))) return TRUE;
            break;
        case WM_CREATE:
            g_window = window;
            g_status = CreateWindowExW(0, L"STATIC", L"Ready", WS_CHILD | WS_VISIBLE,
                24, 24, 650, 36, window, reinterpret_cast<HMENU>(StatusLabelId), g_instance, nullptr);
            g_frameRate = CreateWindowExW(0, WC_COMBOBOXW, L"",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 24, 82, 120, 220,
                window, reinterpret_cast<HMENU>(FrameRateComboId), g_instance, nullptr);
            SendMessageW(g_frameRate, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"30 FPS"));
            SendMessageW(g_frameRate, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"60 FPS"));
            SendMessageW(g_frameRate, CB_SETCURSEL, 0, 0);
            CreateWindowExW(0, L"STATIC", L"H.264 encoder", WS_CHILD | WS_VISIBLE,
                24, 366, 120, 22, window, nullptr, g_instance, nullptr);
            g_encoderPreference = CreateWindowExW(0, WC_COMBOBOXW, L"",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 24, 390, 220, 160,
                window, reinterpret_cast<HMENU>(EncoderPreferenceComboId), g_instance, nullptr);
            SendMessageW(g_encoderPreference, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Prefer hardware (fallback to software)"));
            SendMessageW(g_encoderPreference, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Hardware only"));
            SendMessageW(g_encoderPreference, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Software only"));
            SendMessageW(g_encoderPreference, CB_SETCURSEL, 0, 0);
            CreateWindowExW(0, L"BUTTON", L"Start Recording", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                164, 80, 150, 32, window, reinterpret_cast<HMENU>(StartButtonId), g_instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Stop Recording", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                326, 80, 150, 32, window, reinterpret_cast<HMENU>(StopButtonId), g_instance, nullptr);
            g_systemAudioCheck = CreateWindowExW(0, L"BUTTON", L"System audio (loopback)",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 24, 132, 190, 28, window,
                reinterpret_cast<HMENU>(SystemAudioCheckId), g_instance, nullptr);
            SendMessageW(g_systemAudioCheck, BM_SETCHECK, BST_CHECKED, 0);
            g_microphoneCheck = CreateWindowExW(0, L"BUTTON", L"Microphone",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 230, 132, 150, 28, window,
                reinterpret_cast<HMENU>(MicrophoneCheckId), g_instance, nullptr);
            SendMessageW(g_microphoneCheck, BM_SETCHECK, BST_CHECKED, 0);
            g_microphoneCombo = CreateWindowExW(0, WC_COMBOBOXW, L"",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 390, 128, 300, 220, window,
                reinterpret_cast<HMENU>(MicrophoneComboId), g_instance, nullptr);
            CreateWindowExW(0, L"STATIC", L"System audio output", WS_CHILD | WS_VISIBLE, 24, 164, 92, 24, window, nullptr, g_instance, nullptr);
            g_audioOutputCombo = CreateWindowExW(0, WC_COMBOBOXW, L"",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 120, 160, 570, 220, window,
                reinterpret_cast<HMENU>(AudioOutputComboId), g_instance, nullptr);
            g_displayCombo = CreateWindowExW(0, WC_COMBOBOXW, L"",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 24, 184, 650, 220, window,
                reinterpret_cast<HMENU>(DisplayComboId), g_instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Refresh sources", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                500, 80, 150, 32, window, reinterpret_cast<HMENU>(RefreshSourcesButtonId), g_instance, nullptr);
            RefreshSources();
            g_details = CreateWindowExW(0, L"STATIC", L"Selected DXGI display | H.264 MP4 | Audio: 48 kHz AAC tracks",
                WS_CHILD | WS_VISIBLE, 24, 230, 650, 100, window,
                reinterpret_cast<HMENU>(DetailsLabelId), g_instance, nullptr);
            CreateWindowExW(0, L"STATIC", L"Region X", WS_CHILD | WS_VISIBLE, 24, 460, 52, 24, window, nullptr, g_instance, nullptr);
            g_regionX = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER,
                80, 460, 90, 26, window, reinterpret_cast<HMENU>(RegionXId), g_instance, nullptr);
            CreateWindowExW(0, L"STATIC", L"Y", WS_CHILD | WS_VISIBLE, 190, 460, 32, 24, window, nullptr, g_instance, nullptr);
            g_regionY = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER,
                230, 460, 90, 26, window, reinterpret_cast<HMENU>(RegionYId), g_instance, nullptr);
            CreateWindowExW(0, L"STATIC", L"Width", WS_CHILD | WS_VISIBLE, 330, 460, 44, 24, window, nullptr, g_instance, nullptr);
            g_regionWidth = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER,
                380, 460, 90, 26, window, reinterpret_cast<HMENU>(RegionWidthId), g_instance, nullptr);
            CreateWindowExW(0, L"STATIC", L"Height", WS_CHILD | WS_VISIBLE, 480, 460, 52, 24, window, nullptr, g_instance, nullptr);
            g_regionHeight = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER,
                540, 460, 90, 26, window, reinterpret_cast<HMENU>(RegionHeightId), g_instance, nullptr);
            SetTimer(window, RefreshTimerId, 500, nullptr);
            UpdateStatus();
            ThemeManager::Instance().ApplyToWindow(window);
            return 0;
        case WM_SIZE: LayoutControls(window); return 0;
        case WM_NOTIFY:
        {
            const auto* notification = reinterpret_cast<const NMHDR*>(lParam);
            if (notification && notification->code == NM_CUSTOMDRAW)
                return ThemeManager::Instance().HandleCustomDraw(notification);
            break;
        }
        case WM_COMMAND:
            if (LOWORD(wParam) == StartButtonId) { StartRecording(); return 0; }
            if (LOWORD(wParam) == StopButtonId) { StopRecording(); return 0; }
            if (LOWORD(wParam) == RefreshSourcesButtonId) { RefreshSources(); UpdateStatus(); return 0; }
            if (HIWORD(wParam) == CBN_SELCHANGE &&
                (LOWORD(wParam) == DisplayComboId || LOWORD(wParam) == MicrophoneComboId || LOWORD(wParam) == AudioOutputComboId))
            { g_sourceWarning.clear(); UpdateStatus(); return 0; }
            break;
        case WM_DISPLAYCHANGE:
        case WM_DEVICECHANGE:
            if (!g_recorder.IsRecording()) { RefreshSources(); UpdateStatus(); }
            return 0;
        case WM_TIMER:
            if (wParam == RefreshTimerId) { UpdateStatus(); return 0; }
            break;
        case WM_CLOSE: StopRecording(); DestroyWindow(window); return 0;
        case WM_DESTROY:
            GetThemeChangeDispatcher().Unsubscribe(window);
            ThemeManager::Instance().ClearRootIdentity(window);
            KillTimer(window, RefreshTimerId);
            g_window = nullptr; g_status = nullptr; g_details = nullptr; g_frameRate = nullptr;
            g_encoderPreference = nullptr; g_microphoneCombo = nullptr; g_systemAudioCheck = nullptr; g_microphoneCheck = nullptr; g_displayCombo = nullptr; g_audioOutputCombo = nullptr;
            g_regionX = nullptr; g_regionY = nullptr; g_regionWidth = nullptr; g_regionHeight = nullptr;
            g_microphones.clear(); g_audioOutputs.clear(); g_displays.clear();
            g_sourcesInitialized = false;
            g_sourceWarning.clear();
            return 0;
        default: break;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
}
bool ShowCreatorStudioWindow(HWND owner, HINSTANCE instance,
    std::function<void(const std::filesystem::path&)> onRecordingValidated)
{
    g_onRecordingValidated = std::move(onRecordingValidated);
    if (g_window) { ShowWindow(g_window, SW_SHOW); SetForegroundWindow(g_window); return true; }
    g_instance = instance;
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WindowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    windowClass.lpszClassName = WindowClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    g_window = CreateWindowExW(WS_EX_TOOLWINDOW, WindowClassName,
        L"GPlatform Creator Studio — Screen Recording", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 820, 560, owner, nullptr, instance, nullptr);
    if (!g_window) return false;
    ThemeManager::Instance().SetRootIdentity(g_window, "gplatform.creator-studio");
    GetThemeChangeDispatcher().Subscribe(g_window,
        [](HWND root, const ThemeChangeSet&) {
            ThemeManager::Instance().ApplyToWindow(root);
            RECT client{};
            if (GetClientRect(root, &client))
                SendMessageW(root, WM_SIZE, SIZE_RESTORED,
                    MAKELPARAM(client.right - client.left, client.bottom - client.top));
            InvalidateRect(root, nullptr, FALSE);
        });
    (void)ThemeManager::Instance().RegisterWidgetTreeLogicalIdentities(g_window);
    ThemeManager::Instance().ApplyToWindow(g_window);
    ShowWindow(g_window, SW_SHOW); UpdateWindow(g_window);
    return true;
}
void CloseCreatorStudioWindow() noexcept
{
    if (g_window) SendMessageW(g_window, WM_CLOSE, 0, 0);
    else g_recorder.Stop();
}
}
