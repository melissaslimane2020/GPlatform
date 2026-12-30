#include "GPlatform/Editor/Win32WidgetStylingAdapter.hpp"

#include <algorithm>
#include <array>
#include <cwchar>
#include <iterator>
#include <vector>

namespace GPlatform::Editor
{
    namespace
    {
        bool IsButton(HWND window) noexcept
        {
            wchar_t name[32]{};
            return GetClassNameW(window, name, static_cast<int>(std::size(name))) > 0 &&
                _wcsicmp(name, L"Button") == 0;
        }

        bool IsTitle(HWND window) noexcept
        {
            wchar_t name[32]{};
            if (GetClassNameW(window, name, static_cast<int>(std::size(name))) <= 0 ||
                _wcsicmp(name, L"Static") != 0) return false;
            RECT rect{};
            return GetWindowRect(window, &rect) && rect.right - rect.left >= 160 && rect.bottom - rect.top <= 30;
        }

        COLORREF StateBackground(const ThemePalette& palette, WidgetVisualState state) noexcept
        {
            switch (state)
            {
            case WidgetVisualState::Hover: return palette.buttonHover;
            case WidgetVisualState::Pressed: return palette.buttonPressed;
            case WidgetVisualState::Selected: return palette.selectionBackground;
            case WidgetVisualState::Checked: return palette.accent;
            case WidgetVisualState::Expanded: return palette.panelHeader;
            case WidgetVisualState::Collapsed: return palette.panelHeader;
            case WidgetVisualState::Error: return palette.error;
            case WidgetVisualState::Warning: return palette.warning;
            case WidgetVisualState::Loading: return palette.accent;
            case WidgetVisualState::Disabled: return palette.panelHeader;
            default: return palette.buttonBackground;
            }
        }

        COLORREF StateForeground(const ThemePalette& palette, WidgetVisualState state) noexcept
        {
            if (state == WidgetVisualState::Disabled) return palette.textSecondary;
            if (state == WidgetVisualState::Selected) return palette.selectionText;
            if (state == WidgetVisualState::Error || state == WidgetVisualState::Warning ||
                state == WidgetVisualState::Loading || state == WidgetVisualState::Checked)
                return palette.textPrimary;
            return palette.textPrimary;
        }

        void DrawButtonSurface(const DRAWITEMSTRUCT& item, const ThemePalette& palette,
            const ThemeMetrics& metrics, const ResolvedWidgetStyle& style, WidgetVisualState state) noexcept
        {
            const COLORREF fill = style.background != CLR_INVALID ? style.background : StateBackground(palette, state);
            const COLORREF border = style.border != CLR_INVALID ? style.border : palette.border;
            const COLORREF foreground = style.foreground != CLR_INVALID ? style.foreground : StateForeground(palette, state);
            const int thickness = style.borderThickness >= 0 ? style.borderThickness : metrics.borderThickness;
            const int radius = style.cornerRadius >= 0 ? style.cornerRadius : metrics.buttonCornerRadius;
            HBRUSH brush = CreateSolidBrush(fill);
            HPEN pen = CreatePen(PS_SOLID, (std::max)(1, thickness), border);
            if (!brush || !pen) { if (brush) DeleteObject(brush); if (pen) DeleteObject(pen); return; }
            const HGDIOBJ oldBrush = SelectObject(item.hDC, brush);
            const HGDIOBJ oldPen = SelectObject(item.hDC, pen);
            RECT rect = item.rcItem;
            InflateRect(&rect, -1, -1);
            RoundRect(item.hDC, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
            SetBkMode(item.hDC, TRANSPARENT);
            SetTextColor(item.hDC, foreground);
            wchar_t text[512]{};
            GetWindowTextW(item.hwndItem, text, static_cast<int>(std::size(text)));
            DrawTextW(item.hDC, text, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            if ((item.itemState & ODS_FOCUS) != 0) { InflateRect(&rect, -5, -5); DrawFocusRect(item.hDC, &rect); }
            SelectObject(item.hDC, oldBrush);
            SelectObject(item.hDC, oldPen);
            DeleteObject(brush);
            DeleteObject(pen);
        }

        bool IsListOrCombo(UINT type) noexcept { return type == ODT_LISTBOX || type == ODT_COMBOBOX; }
    }

    Win32WidgetStylingAdapter::Win32WidgetStylingAdapter(WidgetStylingEngine& engine) noexcept : m_engine(&engine) {}

    Win32WidgetStylingAdapter::~Win32WidgetStylingAdapter()
    {
        for (const auto& [key, window] : m_widgetWindows) {
            (void)key;
            if (IsWindow(window)) RemoveWindowSubclass(window, WidgetInputProc, InputSubclassId);
        }
        m_widgetWindows.clear();
        ReleaseResources();
    }

    void Win32WidgetStylingAdapter::ReleaseResources() noexcept
    {
        if (m_bodyFont) DeleteObject(m_bodyFont);
        if (m_titleFont) DeleteObject(m_titleFont);
        if (m_windowBrush) DeleteObject(m_windowBrush);
        if (m_panelBrush) DeleteObject(m_panelBrush);
        if (m_controlBrush) DeleteObject(m_controlBrush);
        if (m_buttonBrush) DeleteObject(m_buttonBrush);
        if (m_menuBrush) DeleteObject(m_menuBrush);
        for (auto& [key, font] : m_widgetFonts) { (void)key; if (font) DeleteObject(font); }
        for (auto& [key, brush] : m_widgetBrushes) { (void)key; if (brush) DeleteObject(brush); }
        m_bodyFont = m_titleFont = nullptr;
        m_windowBrush = m_panelBrush = m_controlBrush = m_buttonBrush = m_menuBrush = nullptr;
        m_widgetFonts.clear();
        for (auto& [key, brush] : m_stateBrushes) { (void)key; if (brush) DeleteObject(brush); }
        m_stateBrushes.clear();
        m_widgetBrushes.clear();
    }

    void Win32WidgetStylingAdapter::RebuildResources(const ThemePalette& palette, const ThemeMetrics& metrics) noexcept
    {
        ReleaseResources();
        m_palette = palette;
        m_metrics = metrics;
        m_bodyFont = CreateFontW(-MulDiv(metrics.bodyFontPoints, 96, 72), 0, 0, 0, FW_NORMAL,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        m_titleFont = CreateFontW(-MulDiv(metrics.titleFontPoints, 96, 72), 0, 0, 0, FW_SEMIBOLD,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        m_windowBrush = CreateSolidBrush(palette.windowBackground);
        m_panelBrush = CreateSolidBrush(palette.panelBackground);
        m_controlBrush = CreateSolidBrush(palette.controlBackground);
        m_buttonBrush = CreateSolidBrush(palette.buttonBackground);
        m_menuBrush = CreateSolidBrush(palette.menuBackground);
        if (!m_engine) return;
        try
        {
            for (const auto& [key, style] : m_engine->BaseStyles())
            {
                if (style.background != CLR_INVALID) {
                    if (HBRUSH brush = CreateSolidBrush(style.background)) {
                        try { m_widgetBrushes.emplace(key, brush); }
                        catch (...) { DeleteObject(brush); throw; }
                    }
                }
                if (style.fontPoints < 0 && style.fontFace.empty() && style.fontWeight < 0) continue;
                const int points = style.fontPoints >= 0 ? style.fontPoints : metrics.bodyFontPoints;
                const int weight = style.fontWeight >= 0 ? style.fontWeight : FW_NORMAL;
                const wchar_t* face = style.fontFace.empty() ? L"Segoe UI" : style.fontFace.c_str();
                if (HFONT font = CreateFontW(-MulDiv(points, 96, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                    DEFAULT_PITCH | FF_DONTCARE, face)) {
                    try { m_widgetFonts.emplace(key, font); }
                    catch (...) { DeleteObject(font); throw; }
                }
            }
        }
        catch (...) { /* Keep all successfully created resources owned and releasable. */ }
        for (const auto& [key, window] : m_widgetWindows) {
            (void)key;
            if (IsWindow(window)) InvalidateRect(window, nullptr, TRUE);
        }
    }

    HBRUSH Win32WidgetStylingAdapter::BrushForState(const std::string& key, WidgetVisualState state, COLORREF color) noexcept
    {
        if (key.empty()) return nullptr;
        HBRUSH created = nullptr;
        try
        {
            const std::string cacheKey = key + "#" + std::to_string(static_cast<unsigned>(state));
            const auto found = m_stateBrushes.find(cacheKey);
            if (found != m_stateBrushes.end()) {
                if (found->second && GetObjectType(found->second) == OBJ_BRUSH) {
                    LOGBRUSH current{};
                    if (GetObjectW(found->second, sizeof(current), &current) == static_cast<int>(sizeof(current)) && current.lbColor == color)
                        return found->second;
                    DeleteObject(found->second);
                }
                m_stateBrushes.erase(found);
            }
            created = CreateSolidBrush(color);
            if (!created) return nullptr;
            m_stateBrushes.emplace(cacheKey, created);
            return created;
        }
        catch (...) { if (created) DeleteObject(created); return nullptr; }
    }

    WidgetVisualState Win32WidgetStylingAdapter::NativeState(HWND widget) const noexcept
    {
        if (!IsWindowEnabled(widget)) return WidgetVisualState::Disabled;
        if (GetCapture() == widget && (GetKeyState(VK_LBUTTON) & 0x8000) != 0) return WidgetVisualState::Pressed;
        const WidgetVisualState current = m_engine && m_resolver ?
            m_engine->GetState(m_resolver(widget)) : WidgetVisualState::Normal;
        // Priority: Disabled > Pressed > native Checked > explicit semantic/selection
        // state > Focus > Hover > Normal. Explicit Error/Warning/Loading and
        // tree expansion states are retained until the owning control changes them.
        if (current == WidgetVisualState::Pressed) return current;
        wchar_t className[32]{};
        if (GetClassNameW(widget, className, static_cast<int>(std::size(className))) > 0 &&
            _wcsicmp(className, L"Button") == 0) {
            const LONG_PTR type = GetWindowLongPtrW(widget, GWL_STYLE) & BS_TYPEMASK;
            const bool checkable = type == BS_CHECKBOX || type == BS_AUTOCHECKBOX ||
                type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON || type == BS_3STATE ||
                type == BS_AUTO3STATE;
            if (checkable && SendMessageW(widget, BM_GETCHECK, 0, 0) != BST_UNCHECKED)
                return WidgetVisualState::Checked;
        }
        if (current == WidgetVisualState::Checked || current == WidgetVisualState::Selected ||
            current == WidgetVisualState::Error || current == WidgetVisualState::Warning ||
            current == WidgetVisualState::Loading || current == WidgetVisualState::Expanded ||
            current == WidgetVisualState::Collapsed) return current;
        if (GetFocus() == widget) return WidgetVisualState::Focus;
        return current;
    }

    ResolvedWidgetStyle Win32WidgetStylingAdapter::ResolveKey(const std::string& key, WidgetVisualState state) noexcept
    {
        if (!m_engine || key.empty()) return {};
        try
        {
            const ThemeWidgetStyle empty{};
            const auto* base = m_engine->FindBaseStyle(key);
            auto resolved = m_engine->ResolveForState(key, base ? *base : empty, state);
            if (state == WidgetVisualState::Hover && resolved.background == CLR_INVALID && resolved.hover != CLR_INVALID)
                resolved.background = resolved.hover;
            if (state == WidgetVisualState::Pressed && resolved.background == CLR_INVALID && resolved.pressed != CLR_INVALID)
                resolved.background = resolved.pressed;
            return resolved;
        }
        catch (...) { return {}; }
    }

    ResolvedWidgetStyle Win32WidgetStylingAdapter::Resolve(HWND widget, WidgetKeyResolver resolver,
        WidgetVisualState state) noexcept
    {
        if (!resolver) return {};
        try { return ResolveKey(resolver(widget), state); }
        catch (...) { return {}; }
    }

    BOOL CALLBACK Win32WidgetStylingAdapter::ApplyChild(HWND child, LPARAM parameter) noexcept
    {
        auto* context = reinterpret_cast<ApplyContext*>(parameter);
        if (!context || !context->adapter || !IsWindow(child)) return TRUE;
        auto& self = *context->adapter;
        try
        {
        const std::string key = context->resolver ? context->resolver(child) : std::string{};
        const ThemeWidgetStyle* style = self.m_engine && !key.empty() ? self.m_engine->FindBaseStyle(key) : nullptr;
        const auto font = style && self.m_widgetFonts.contains(key) ? self.m_widgetFonts.at(key) :
            (IsTitle(child) ? self.m_titleFont : self.m_bodyFont);
        if (font) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        if (style)
        {
            EnableWindow(child, style->enabled ? TRUE : FALSE);
            ShowWindow(child, style->visible ? SW_SHOWNA : SW_HIDE);
            if (style->width > 0 || style->height > 0)
            {
                RECT bounds{};
                if (GetWindowRect(child, &bounds))
                {
                    HWND parent = GetParent(child);
                    POINT origin{bounds.left, bounds.top};
                    if (parent) ScreenToClient(parent, &origin);
                    SetWindowPos(child, nullptr, origin.x, origin.y,
                        style->width > 0 ? style->width : bounds.right - bounds.left,
                        style->height > 0 ? style->height : bounds.bottom - bounds.top,
                        SWP_NOZORDER | SWP_NOACTIVATE);
                }
            }
        }
        for (auto it = self.m_widgetWindows.begin(); it != self.m_widgetWindows.end();) {
            if (it->second == child) it = self.m_widgetWindows.erase(it);
            else ++it;
        }
        bool tracked = false;
        if (!key.empty()) {
            self.m_widgetWindows.emplace(key, child);
            tracked = true;
        }
        if (tracked) {
            if (!SetWindowSubclass(child, WidgetInputProc, InputSubclassId, reinterpret_cast<DWORD_PTR>(&self))) {
                for (auto it = self.m_widgetWindows.begin(); it != self.m_widgetWindows.end();) {
                    if (it->second == child) it = self.m_widgetWindows.erase(it);
                    else ++it;
                }
            }
        } else {
            RemoveWindowSubclass(child, WidgetInputProc, InputSubclassId);
        }
        if (IsButton(child))
        {
            const LONG_PTR nativeStyle = GetWindowLongPtrW(child, GWL_STYLE);
            const LONG_PTR type = nativeStyle & BS_TYPEMASK;
            if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON)
                SetWindowLongPtrW(child, GWL_STYLE, (nativeStyle & ~BS_TYPEMASK) | BS_OWNERDRAW);
        }
        InvalidateRect(child, nullptr, TRUE);
        }
        catch (...) { RemoveWindowSubclass(child, WidgetInputProc, InputSubclassId); }
        return TRUE;
    }

    LRESULT CALLBACK Win32WidgetStylingAdapter::WidgetInputProc(HWND window, UINT message,
        WPARAM wParam, LPARAM lParam, UINT_PTR subclassId, DWORD_PTR referenceData) noexcept
    {
        auto* self = reinterpret_cast<Win32WidgetStylingAdapter*>(referenceData);
        if (self && self->m_engine && self->m_resolver)
        {
            WidgetVisualState state = self->m_engine->GetState(self->m_resolver(window));
            bool update = true;
            if (!IsWindowEnabled(window) && message != WM_ENABLE && message != WM_NCDESTROY) {
                state = WidgetVisualState::Disabled;
                update = false;
            }
            switch (message)
            {
            case WM_MOUSEMOVE: {
                state = WidgetVisualState::Hover;
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
                (void)TrackMouseEvent(&track);
                break;
            }
            case WM_MOUSELEAVE:
                state = !IsWindowEnabled(window) ? WidgetVisualState::Disabled :
                    GetFocus() == window ? WidgetVisualState::Focus : WidgetVisualState::Normal;
                break;
            case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
                state = WidgetVisualState::Pressed;
                break;
            case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
                state = IsWindowEnabled(window) ? WidgetVisualState::Hover : WidgetVisualState::Disabled;
                break;
            case WM_SETFOCUS:
                state = WidgetVisualState::Focus;
                break;
            case WM_KEYDOWN:
                if (wParam == VK_SPACE || wParam == VK_RETURN) state = WidgetVisualState::Pressed;
                else update = false;
                break;
            case WM_KEYUP:
                if (wParam == VK_SPACE || wParam == VK_RETURN)
                    state = GetFocus() == window ? WidgetVisualState::Focus : WidgetVisualState::Normal;
                else update = false;
                break;
            case BM_SETCHECK:
                state = wParam == BST_UNCHECKED ? WidgetVisualState::Normal : WidgetVisualState::Checked;
                break;
            case WM_KILLFOCUS:
                state = IsWindowEnabled(window) ? WidgetVisualState::Normal : WidgetVisualState::Disabled;
                break;
            case WM_ENABLE:
                state = wParam ? WidgetVisualState::Normal : WidgetVisualState::Disabled;
                break;
            case WM_CAPTURECHANGED:
                state = !IsWindowEnabled(window) ? WidgetVisualState::Disabled :
                    GetFocus() == window ? WidgetVisualState::Focus : WidgetVisualState::Normal;
                break;
            default: update = false; break;
            }
            if (update) {
                try { (void)self->m_engine->SetState(self->m_resolver(window), state); InvalidateRect(window, nullptr, FALSE); }
                catch (...) {}
            }
            else if (!IsWindowEnabled(window)) {
                try { (void)self->m_engine->SetState(self->m_resolver(window), WidgetVisualState::Disabled); }
                catch (...) {}
            }
        }
        if (message == WM_NCDESTROY) {
            if (self) {
                for (auto it = self->m_widgetWindows.begin(); it != self->m_widgetWindows.end();) {
                    if (it->second == window) it = self->m_widgetWindows.erase(it);
                    else ++it;
                }
            }
            RemoveWindowSubclass(window, WidgetInputProc, subclassId);
        }
        return DefSubclassProc(window, message, wParam, lParam);
    }

    void Win32WidgetStylingAdapter::ApplyToWindow(HWND root, WidgetKeyResolver resolver) noexcept
    {
        if (!root || !IsWindow(root) || !resolver) return;
        m_resolver = resolver;
        ApplyContext context{this, resolver};
        EnumChildWindows(root, ApplyChild, reinterpret_cast<LPARAM>(&context));
        InvalidateRect(root, nullptr, TRUE);
        RedrawWindow(root, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
    }

    void Win32WidgetStylingAdapter::InvalidateWidget(const std::string& key) noexcept
    {
        if (key.empty()) return;
        try {
            const auto range = m_widgetWindows.equal_range(key);
            for (auto it = range.first; it != range.second; ++it)
                if (IsWindow(it->second)) InvalidateRect(it->second, nullptr, TRUE);
        } catch (...) {}
    }

    HBRUSH Win32WidgetStylingAdapter::HandleColorMessage(UINT message, WPARAM wParam, LPARAM lParam,
        WidgetKeyResolver resolver) noexcept
    {
        const HDC dc = reinterpret_cast<HDC>(wParam);
        const HWND control = reinterpret_cast<HWND>(lParam);
        if (!dc) return m_windowBrush;
        try
        {
        const std::string key = resolver ? resolver(control) : std::string{};
        const auto* style = m_engine && !key.empty() ? m_engine->FindBaseStyle(key) : nullptr;
        const auto brush = m_widgetBrushes.find(key);
        const WidgetVisualState state = NativeState(control);
        const auto resolved = Resolve(control, resolver, state);
        const COLORREF foreground = resolved.foreground != CLR_INVALID ? resolved.foreground : StateForeground(m_palette, state);
        const COLORREF inheritedBackground = message == WM_CTLCOLORBTN ? m_palette.buttonBackground :
            (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX) ? m_palette.controlBackground :
            message == WM_CTLCOLORMSGBOX ? m_palette.windowBackground : m_palette.panelBackground;
        const COLORREF background = resolved.background != CLR_INVALID ? resolved.background :
            (style && style->background != CLR_INVALID ? style->background : inheritedBackground);
        SetTextColor(dc, foreground);
        SetBkColor(dc, background);
        if (message == WM_CTLCOLORSTATIC && resolved.background == CLR_INVALID &&
            (!style || style->background == CLR_INVALID)) SetBkMode(dc, TRANSPARENT);
        if (HBRUSH stateBrush = BrushForState(key, state, background)) return stateBrush;
        if (brush != m_widgetBrushes.end() && style && style->background != CLR_INVALID) return brush->second;
        if (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX || message == WM_CTLCOLORSCROLLBAR) return m_controlBrush;
        if (message == WM_CTLCOLORBTN) return m_buttonBrush;
        if (message == WM_CTLCOLORSTATIC || message == WM_CTLCOLORDLG) return m_panelBrush;
        return m_windowBrush;
        }
        catch (...) { return m_windowBrush; }
    }

    bool Win32WidgetStylingAdapter::DrawItem(const DRAWITEMSTRUCT* item, WidgetKeyResolver resolver) noexcept
    {
        if (!item || !resolver) return false;
        try
        {
        const std::string key = item->CtlType == ODT_MENU ? "system/menu" : resolver(item->hwndItem);
        WidgetVisualState state = WidgetVisualState::Normal;
        if ((item->itemState & ODS_DISABLED) != 0) state = WidgetVisualState::Disabled;
        else if ((item->itemState & ODS_SELECTED) != 0)
            state = (IsListOrCombo(item->CtlType) || item->CtlType == ODT_MENU) ?
                WidgetVisualState::Selected : WidgetVisualState::Pressed;
        else if ((item->itemState & ODS_CHECKED) != 0) state = WidgetVisualState::Checked;
        else if ((item->itemState & ODS_HOTLIGHT) != 0) state = WidgetVisualState::Hover;
        else if ((item->itemState & ODS_FOCUS) != 0) state = WidgetVisualState::Focus;
        const auto resolved = item->CtlType == ODT_MENU ? ResolveKey(key, state) : Resolve(item->hwndItem, resolver, state);
        if (item->CtlType == ODT_MENU)
        {
            const COLORREF background = resolved.background != CLR_INVALID ? resolved.background :
                (state == WidgetVisualState::Normal ? m_palette.menuBackground : StateBackground(m_palette, state));
            const COLORREF foreground = resolved.foreground != CLR_INVALID ? resolved.foreground : StateForeground(m_palette, state);
            HBRUSH brush = CreateSolidBrush(background);
            if (!brush) return false;
            FillRect(item->hDC, &item->rcItem, brush);
            DeleteObject(brush);
            wchar_t text[512]{};
            GetMenuStringW(reinterpret_cast<HMENU>(item->hwndItem), item->itemID, text,
                static_cast<int>(std::size(text)), MF_BYCOMMAND);
            SetBkMode(item->hDC, TRANSPARENT);
            SetTextColor(item->hDC, foreground);
            RECT bounds = item->rcItem;
            InflateRect(&bounds, -8, 0);
            DrawTextW(item->hDC, text, -1, &bounds, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            if ((item->itemState & ODS_FOCUS) != 0) { InflateRect(&bounds, -2, -2); DrawFocusRect(item->hDC, &bounds); }
            return true;
        }
        if (item->CtlType == ODT_BUTTON)
        {
            DrawButtonSurface(*item, m_palette, m_metrics, resolved, state);
            return true;
        }
        if (item->CtlType == ODT_STATIC || IsListOrCombo(item->CtlType))
        {
            const bool selected = state == WidgetVisualState::Pressed || state == WidgetVisualState::Selected;
            const COLORREF defaultBackground = item->CtlType == ODT_STATIC ? m_palette.panelBackground :
                state == WidgetVisualState::Normal ? m_palette.controlBackground : StateBackground(m_palette, state);
            const COLORREF background = resolved.background != CLR_INVALID ? resolved.background :
                (selected ? m_palette.selectionBackground : defaultBackground);
            const COLORREF foreground = resolved.foreground != CLR_INVALID ? resolved.foreground :
                (selected ? m_palette.selectionText : StateForeground(m_palette, state));
            HBRUSH brush = CreateSolidBrush(background);
            if (!brush) return false;
            FillRect(item->hDC, &item->rcItem, brush);
            DeleteObject(brush);
            if (item->CtlType == ODT_STATIC) return true;
            if (item->itemID == static_cast<UINT>(-1)) return true;
            std::vector<wchar_t> text(4096, L'\0');
            const UINT message = item->CtlType == ODT_LISTBOX ? LB_GETTEXT : CB_GETLBTEXT;
            const LRESULT length = SendMessageW(item->hwndItem, message, item->itemID, reinterpret_cast<LPARAM>(text.data()));
            if (length >= 0) {
                SetBkMode(item->hDC, TRANSPARENT);
                SetTextColor(item->hDC, foreground);
                RECT bounds = item->rcItem;
                InflateRect(&bounds, -4, 0);
                DrawTextW(item->hDC, text.data(), static_cast<int>((std::min)(static_cast<LRESULT>(text.size() - 1), length)),
                    &bounds, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            }
            if ((item->itemState & ODS_FOCUS) != 0) { RECT bounds = item->rcItem; InflateRect(&bounds, -2, -2); DrawFocusRect(item->hDC, &bounds); }
            return true;
        }
        return false;
        }
        catch (...) { return false; }
    }

    LRESULT Win32WidgetStylingAdapter::HandleCustomDraw(const NMHDR* notification, WidgetKeyResolver resolver) noexcept
    {
        if (!notification || notification->code != NM_CUSTOMDRAW || !resolver) return 0;
        const auto* draw = reinterpret_cast<const NMCUSTOMDRAW*>(notification);
        if (draw->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if (draw->dwDrawStage != CDDS_ITEMPREPAINT) return CDRF_DODEFAULT;
        WidgetVisualState state = WidgetVisualState::Normal;
        if ((draw->uItemState & CDIS_DISABLED) != 0) state = WidgetVisualState::Disabled;
        else if ((draw->uItemState & CDIS_SELECTED) != 0) state = WidgetVisualState::Selected;
        else if ((draw->uItemState & CDIS_HOT) != 0) state = WidgetVisualState::Hover;
        else if ((draw->uItemState & CDIS_FOCUS) != 0) state = WidgetVisualState::Focus;
        const auto resolved = Resolve(notification->hwndFrom, resolver, state);
        const COLORREF foreground = resolved.foreground != CLR_INVALID
            ? resolved.foreground : StateForeground(m_palette, state);
        const COLORREF background = resolved.background != CLR_INVALID
            ? resolved.background
            : (state == WidgetVisualState::Selected
                ? m_palette.selectionBackground : StateBackground(m_palette, state));
        // NMCUSTOMDRAW exposes an HDC, not clrText/clrTextBk fields. Apply
        // the resolved colors to that device context for this paint stage.
        SetTextColor(draw->hdc, foreground);
        SetBkColor(draw->hdc, background);
        return CDRF_DODEFAULT;
    }
}
