// UIA adapter (Windows): exposes the Fluido accessibility tree through the
// UI Automation provider API.
//
// The window is subclassed to answer WM_GETOBJECT, the moment a screen
// reader asks for the tree. Every node is an IRawElementProviderFragment
// in the window's fragment tree; actions come back on the host thread
// through the adapter's request queue. UIA calls the providers from its
// own threads, so the tree snapshot is handed out as an immutable
// reference-counted copy.

#include "accessibility/access_adapter.hpp"

#include <fluido/context.hpp>

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <uiautomationcore.h>
#include <uiautomationcoreapi.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fluido {

namespace {

// Converts a UTF-8 string to a wide one for the UIA properties.
std::wstring to_wide(const std::string& text) {
    if (text.empty()) {
        return std::wstring();
    }
    const int size = MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

UIA_CONTROLTYPEID control_type(const AccessNode& node) {
    if (node.id == root_id()) {
        return UIA_WindowControlTypeId;
    }
    switch (node.group) {
        case AccessGroup::Window: return UIA_PaneControlTypeId;
        case AccessGroup::Dialog: return UIA_WindowControlTypeId;
        case AccessGroup::Alert: return UIA_TextControlTypeId;
        case AccessGroup::Tooltip: return UIA_ToolTipControlTypeId;
        case AccessGroup::Group: break;
    }
    switch (node.role) {
        case Role::Button: return UIA_ButtonControlTypeId;
        case Role::Link: return UIA_HyperlinkControlTypeId;
        case Role::CheckBox: return UIA_CheckBoxControlTypeId;
        case Role::Switch: return UIA_CheckBoxControlTypeId;
        case Role::RadioButton: return UIA_RadioButtonControlTypeId;
        case Role::Slider: return UIA_SliderControlTypeId;
        case Role::SpinButton: return UIA_SpinnerControlTypeId;
        case Role::TextInput:
        case Role::SearchInput: return UIA_EditControlTypeId;
        case Role::MultilineTextInput: return UIA_DocumentControlTypeId;
        case Role::PasswordInput: return UIA_EditControlTypeId;
        case Role::Label: return UIA_TextControlTypeId;
        case Role::Heading: return UIA_TextControlTypeId;
        case Role::Tab: return UIA_TabItemControlTypeId;
        case Role::TabList: return UIA_TabControlTypeId;
        case Role::MenuItem: return UIA_MenuItemControlTypeId;
        case Role::ComboBox: return UIA_ComboBoxControlTypeId;
        case Role::ProgressIndicator: return UIA_ProgressBarControlTypeId;
        case Role::Meter: return UIA_ProgressBarControlTypeId;
        case Role::Image: return UIA_ImageControlTypeId;
        case Role::ColorWell: return UIA_ButtonControlTypeId;
        case Role::ScrollView: return UIA_PaneControlTypeId;
        case Role::List: return UIA_ListControlTypeId;
        case Role::ListItem: return UIA_ListItemControlTypeId;
        case Role::Group: return UIA_GroupControlTypeId;
    }
    return UIA_GroupControlTypeId;
}

bool wants_invoke(const AccessNode& node) {
    return node.action_click;
}

class UiaAdapter;

// One node as a UIA fragment. Navigation walks the current snapshot by
// identity, so a client holding an old provider still gets a consistent
// answer while the node lives.
class NodeProvider final
    : public IRawElementProviderSimple
    , public IRawElementProviderFragment
    , public IInvokeProvider
    , public IToggleProvider
    , public IRangeValueProvider
    , public IValueProvider {
  public:
    NodeProvider(UiaAdapter* adapter, const Id& id)
        : adapter_(adapter), id_(id), ref_count_(1) {}

    // IUnknown
    ULONG STDMETHODCALLTYPE AddRef() override {
        return ++ref_count_;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (!out) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_IRawElementProviderSimple
            || riid == IID_IRawElementProviderFragment) {
            *out = static_cast<IRawElementProviderFragment*>(this);
        } else if (riid == IID_IInvokeProvider && has_pattern_invoke()) {
            *out = static_cast<IInvokeProvider*>(this);
        } else if (riid == IID_IToggleProvider && has_pattern_toggle()) {
            *out = static_cast<IToggleProvider*>(this);
        } else if (riid == IID_IRangeValueProvider && has_pattern_range()) {
            *out = static_cast<IRangeValueProvider*>(this);
        } else if (riid == IID_IValueProvider && has_pattern_value()) {
            *out = static_cast<IValueProvider*>(this);
        } else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }

    // IRawElementProviderSimple
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(
        ProviderOptions* options) override {
        *options = ProviderOptions_ServerSideProvider;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown** out) override {
        if (!out) {
            return E_POINTER;
        }
        *out = nullptr;
        if ((pattern == UIA_InvokePatternId && has_pattern_invoke())
            || (pattern == UIA_TogglePatternId && has_pattern_toggle())
            || (pattern == UIA_RangeValuePatternId && has_pattern_range())
            || (pattern == UIA_ValuePatternId && has_pattern_value())) {
            AddRef();
            *out = static_cast<IRawElementProviderFragment*>(this);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property, VARIANT* out) override {
        if (!out) {
            return E_POINTER;
        }
        VariantInit(out);
        const auto snapshot = current();
        const AccessNode* node = snapshot ? find(*snapshot) : nullptr;
        if (!node) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        switch (property) {
            case UIA_ControlTypePropertyId:
                out->vt = VT_I4;
                out->lVal = static_cast<LONG>(control_type(*node));
                break;
            case UIA_NamePropertyId: {
                const std::wstring name = to_wide(node_name(*snapshot, *node));
                if (!name.empty()) {
                    out->vt = VT_BSTR;
                    out->bstrVal = SysAllocString(name.c_str());
                }
                break;
            }
            case UIA_IsEnabledPropertyId:
                out->vt = VT_BOOL;
                out->boolVal = node->disabled ? VARIANT_FALSE : VARIANT_TRUE;
                break;
            case UIA_IsKeyboardFocusablePropertyId:
                out->vt = VT_BOOL;
                out->boolVal = node->action_focus ? VARIANT_TRUE : VARIANT_FALSE;
                break;
            case UIA_HasKeyboardFocusPropertyId:
                out->vt = VT_BOOL;
                out->boolVal =
                    snapshot->focus == node->id ? VARIANT_TRUE : VARIANT_FALSE;
                break;
            case UIA_BoundingRectanglePropertyId: {
                const Rect& r = node->rect;
                const float ppp = snapshot->pixels_per_point;
                out->vt = VT_R8 | VT_ARRAY;
                const SAFEARRAYBOUND bound{4, 0};
                out->parray = SafeArrayCreate(VT_R8, 1, &bound);
                if (out->parray) {
                    double values[4] = {
                        r.min.x * ppp, r.min.y * ppp, r.width() * ppp, r.height() * ppp};
                    for (LONG i = 0; i < 4; ++i) {
                        SafeArrayPutElement(out->parray, &i, &values[i]);
                    }
                }
                break;
            }
            default:
                break;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(
        IRawElementProviderSimple** out) override {
        if (out) {
            *out = nullptr;
        }
        return S_OK;
    }

    // IRawElementProviderFragment
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override {
        if (!out) {
            return E_POINTER;
        }
        const auto snapshot = current();
        const AccessNode* node = snapshot ? find(*snapshot) : nullptr;
        if (!node) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const Rect& r = node->rect;
        const float ppp = snapshot->pixels_per_point;
        out->left = r.min.x * ppp;
        out->top = r.min.y * ppp;
        out->width = r.width() * ppp;
        out->height = r.height() * ppp;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override {
        if (!out) {
            return E_POINTER;
        }
        return adapter_->root_provider()->QueryInterface(
            IID_IRawElementProviderFragmentRoot, reinterpret_cast<void**>(out));
    }
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out) override {
        if (!out) {
            return E_POINTER;
        }
        // The Fluido node id is stable and unique; UIA wants a runtime id
        // per fragment. The first entry is a prefix by convention.
        const int values[3] = {
            UiaAppendRuntimeId(2), static_cast<int>(id_.value & 0xFFFFFFFFu),
            static_cast<int>(id_.value >> 32)};
        *out = SafeArrayCreateVector(VT_I4, 0, 3);
        if (!*out) {
            return E_OUTOFMEMORY;
        }
        for (LONG i = 0; i < 3; ++i) {
            SafeArrayPutElement(*out, &i, &values[i]);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Navigate(
        NavigateDirection direction, IRawElementProviderFragment** out) override {
        if (!out) {
            return E_POINTER;
        }
        *out = nullptr;
        const auto snapshot = current();
        const AccessNode* node = snapshot ? find(*snapshot) : nullptr;
        if (!node) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        switch (direction) {
            case NavigateDirection_Parent: {
                const AccessNode* parent = find_parent(*snapshot, *node);
                if (!parent || parent->id == node->id) {
                    return adapter_->root_provider()->QueryInterface(
                        IID_IRawElementProviderFragment,
                        reinterpret_cast<void**>(out));
                }
                *out = adapter_->provider_for(parent->id);
                break;
            }
            case NavigateDirection_FirstChild: {
                if (!node->children.empty()) {
                    *out = adapter_->provider_for(node->children.front());
                }
                break;
            }
            case NavigateDirection_LastChild: {
                if (!node->children.empty()) {
                    *out = adapter_->provider_for(node->children.back());
                }
                break;
            }
            case NavigateDirection_NextSibling: {
                const AccessNode* parent = find_parent(*snapshot, *node);
                if (parent) {
                    for (std::size_t i = 0; i + 1 < parent->children.size(); ++i) {
                        if (parent->children[i] == node->id) {
                            *out = adapter_->provider_for(parent->children[i + 1]);
                            break;
                        }
                    }
                }
                break;
            }
            case NavigateDirection_PreviousSibling: {
                const AccessNode* parent = find_parent(*snapshot, *node);
                if (parent) {
                    for (std::size_t i = 1; i < parent->children.size(); ++i) {
                        if (parent->children[i] == node->id) {
                            *out = adapter_->provider_for(parent->children[i - 1]);
                            break;
                        }
                    }
                }
                break;
            }
            default:
                break;
        }
        return *out ? S_OK : S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetFocus() override {
        adapter_->request(id_, Action::focus());
        return S_OK;
    }

    // IInvokeProvider
    HRESULT STDMETHODCALLTYPE Invoke() override {
        adapter_->request(id_, Action::click());
        return S_OK;
    }

    // IToggleProvider
    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* out) override {
        const auto snapshot = current();
        const AccessNode* node = snapshot ? find(*snapshot) : nullptr;
        if (!out) {
            return E_POINTER;
        }
        if (!node || !node->toggled) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        *out = *node->toggled ? ToggleState_On : ToggleState_Off;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Toggle() override {
        adapter_->request(id_, Action::click());
        return S_OK;
    }

    // IRangeValueProvider
    HRESULT STDMETHODCALLTYPE get_Value(double* out) override {
        return range_value(
            out, [](const Numeric& n) { return n.value; });
    }
    HRESULT STDMETHODCALLTYPE get_Maximum(double* out) override {
        return range_value(
            out, [](const Numeric& n) { return n.max; });
    }
    HRESULT STDMETHODCALLTYPE get_Minimum(double* out) override {
        return range_value(
            out, [](const Numeric& n) { return n.min; });
    }
    HRESULT STDMETHODCALLTYPE get_LargeChange(double* out) override {
        return range_value(
            out, [](const Numeric& n) { return n.step ? *n.step : 0.0; });
    }
    HRESULT STDMETHODCALLTYPE get_SmallChange(double* out) override {
        return range_value(
            out, [](const Numeric& n) { return n.step ? *n.step : 0.0; });
    }
    HRESULT STDMETHODCALLTYPE SetValue(double value) override {
        adapter_->request(id_, Action::set_number(value));
        return S_OK;
    }

    // IValueProvider
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* out) override {
        if (!out) {
            return E_POINTER;
        }
        const auto snapshot = current();
        const AccessNode* node = snapshot ? find(*snapshot) : nullptr;
        *out = (!node || node->disabled || !node->action_set_value) ? TRUE : FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Value(BSTR* out) override {
        if (!out) {
            return E_POINTER;
        }
        const auto snapshot = current();
        const AccessNode* node = snapshot ? find(*snapshot) : nullptr;
        if (!node) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const std::wstring text = to_wide(node->value);
        *out = SysAllocString(text.c_str());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR value) override {
        const int size = WideCharToMultiByte(
            CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
        std::string text(static_cast<std::size_t>(size > 0 ? size - 1 : 0), '\0');
        if (size > 0) {
            WideCharToMultiByte(
                CP_UTF8, 0, value, -1, text.data(), size, nullptr, nullptr);
        }
        adapter_->request(id_, Action::set_value(text));
        return S_OK;
    }

  private:
    bool has_pattern_invoke() const {
        const auto snapshot = current();
        const AccessNode* node = snapshot ? find(*snapshot) : nullptr;
        return node && node->action_click;
    }
    bool has_pattern_toggle() const {
        const auto snapshot = current();
        const AccessNode* node = snapshot ? find(*snapshot) : nullptr;
        return node && node->toggled.has_value();
    }
    bool has_pattern_range() const {
        const auto snapshot = current();
        const AccessNode* node = snapshot ? find(*snapshot) : nullptr;
        return node && node->numeric.has_value();
    }
    bool has_pattern_value() const {
        const auto snapshot = current();
        const AccessNode* node = snapshot ? find(*snapshot) : nullptr;
        return node && !node->value.empty() && node->numeric == std::nullopt;
    }

    HRESULT range_value(double* out, double (*pick)(const Numeric&)) {
        if (!out) {
            return E_POINTER;
        }
        const auto snapshot = current();
        const AccessNode* node = snapshot ? find(*snapshot) : nullptr;
        if (!node || !node->numeric) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        *out = pick(*node->numeric);
        return S_OK;
    }

    std::shared_ptr<const AccessTree> current() const {
        std::lock_guard<std::mutex> lock(adapter_->tree_mutex_);
        return adapter_->tree_;
    }
    const AccessNode* find(const AccessTree& tree) const {
        for (const AccessNode& node : tree.nodes) {
            if (node.id == id_) {
                return &node;
            }
        }
        return nullptr;
    }
    static const AccessNode* find_parent(const AccessTree& tree, const AccessNode& node) {
        for (const AccessNode& candidate : tree.nodes) {
            for (const Id& child : candidate.children) {
                if (child == node.id) {
                    return &candidate;
                }
            }
        }
        return nullptr;
    }
    static const std::string& node_name(const AccessTree& tree, const AccessNode& node) {
        return node.id == root_id() ? tree.title : node.label;
    }

    UiaAdapter* adapter_;
    Id id_;
    std::atomic<ULONG> ref_count_;
};

// The window itself: the fragment root and the simple provider that
// WM_GETOBJECT hands out.
class RootProvider final
    : public IRawElementProviderSimple
    , public IRawElementProviderFragment
    , public IRawElementProviderFragmentRoot {
  public:
    RootProvider(UiaAdapter* adapter, HWND window)
        : adapter_(adapter), window_(window), ref_count_(1) {}

    ULONG STDMETHODCALLTYPE AddRef() override {
        return ++ref_count_;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (!out) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_IRawElementProviderSimple
            || riid == IID_IRawElementProviderFragment
            || riid == IID_IRawElementProviderFragmentRoot) {
            *out = static_cast<IRawElementProviderFragmentRoot*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    // IRawElementProviderSimple: the window element itself.
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* options) override {
        *options = ProviderOptions_ServerSideProvider | ProviderOptions_UseClientCoordinates;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID, IUnknown** out) override {
        if (out) {
            *out = nullptr;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID, VARIANT* out) override {
        if (out) {
            VariantInit(out);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(
        IRawElementProviderSimple** out) override {
        if (!out) {
            return E_POINTER;
        }
        return UiaHostProviderFromHwnd(window_, out);
    }

    // IRawElementProviderFragmentRoot
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(
        double, double, IRawElementProviderElementInterface** out) override {
        if (out) {
            *out = nullptr;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderElementInterface** out) override {
        if (!out) {
            return E_POINTER;
        }
        std::lock_guard<std::mutex> lock(adapter_->tree_mutex_);
        *out = nullptr;
        if (adapter_->tree_) {
            for (const AccessNode& node : adapter_->tree_->nodes) {
                if (node.id == adapter_->tree_->focus && node.id != root_id()) {
                    *out = adapter_->provider_for(node.id);
                    break;
                }
            }
        }
        return S_OK;
    }

    // IRawElementProviderFragment
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override {
        if (!out) {
            return E_POINTER;
        }
        RECT rect{};
        GetClientRect(window_, &rect);
        out->left = 0.0;
        out->top = 0.0;
        out->width = static_cast<double>(rect.right);
        out->height = static_cast<double>(rect.bottom);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override {
        if (!out) {
            return E_POINTER;
        }
        *out = this;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Navigate(
        NavigateDirection direction, IRawElementProviderFragment** out) override {
        if (!out) {
            return E_POINTER;
        }
        *out = nullptr;
        if (direction == NavigateDirection_FirstChild) {
            std::lock_guard<std::mutex> lock(adapter_->tree_mutex_);
            if (adapter_->tree_ && !adapter_->tree_->nodes.empty()) {
                const std::vector<Id>& children =
                    adapter_->tree_->nodes.back().children;
                if (!children.empty()) {
                    *out = adapter_->provider_for(children.front());
                }
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetFocus() override {
        return S_OK;
    }

    HWND window() const { return window_; }

  private:
    UiaAdapter* adapter_;
    HWND window_;
    std::atomic<ULONG> ref_count_;
};

class UiaAdapter final : public AccessAdapter {
  public:
    explicit UiaAdapter(HWND window) : window_(window) {
        original_proc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            window_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&window_proc)));
        SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        root_ = new RootProvider(this, window_);
    }
    ~UiaAdapter() override {
        if (original_proc_) {
            SetWindowLongPtrW(window_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(original_proc_));
            SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
        }
        {
            std::lock_guard<std::mutex> lock(providers_mutex_);
            for (auto& [id, provider] : providers_) {
                (void)id;
                UiaDisconnectProvider(provider);
                provider->Release();
            }
            providers_.clear();
        }
        if (root_) {
            root_->Release();
            UiaDisconnectProvider(root_);
            root_ = nullptr;
        }
    }

    bool poll(std::vector<Event>& events) override {
        for (const auto& [id, action] : requests_) {
            events.push_back(Event::access(id, action));
        }
        requests_.clear();
        return active_.load();
    }

    void update(const AccessTree& tree) override {
        {
            std::lock_guard<std::mutex> lock(tree_mutex_);
            tree_ = std::make_shared<const AccessTree>(tree);
        }
        active_.store(true);
        // Tell the clients what changed: the structure when nodes came or
        // went, the focus when it moved.
        if (root_) {
            const std::uint64_t structure = structure_hash(tree);
            const Id focus = tree.focus;
            const bool structure_changed = structure != last_structure_;
            const bool focus_changed = !(focus == last_focus_);
            last_structure_ = structure;
            last_focus_ = focus;
            if (structure_changed) {
                UiaRaiseStructureChangedEvent(
                    root_, StructureChangeType_ChildrenInvalidated, nullptr, 0);
            }
            if (focus_changed) {
                UiaRaiseAutomationEvent(root_, UIA_AutomationFocusChangedEventId);
            }
        }
    }

    void request(const Id& id, const Action& action) {
        std::lock_guard<std::mutex> lock(requests_mutex_);
        requests_.emplace_back(id, action);
    }

    NodeProvider* provider_for(const Id& id) {
        std::lock_guard<std::mutex> lock(providers_mutex_);
        const auto it = providers_.find(id.value);
        if (it != providers_.end()) {
            NodeProvider* provider = it->second;
            provider->AddRef();
            return provider;
        }
        NodeProvider* provider = new NodeProvider(this, id);
        providers_.emplace(id.value, provider);
        provider->AddRef();
        return provider;
    }

    RootProvider* root_provider() {
        root_->AddRef();
        return root_;
    }

    void on_get_object(LPARAM lparam, WPARAM wparam, LRESULT* result) {
        // UiaRootObjectId: the request a screen reader makes.
        if (static_cast<LONG64>(lparam) == static_cast<LONG64>(UiaRootObjectId)) {
            active_.store(true);
            *result = UiaReturnRawElementProvider(
                window_, wparam, lparam, root_);
        }
    }

  private:
    static LRESULT CALLBACK window_proc(
        HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        UiaAdapter* self =
            reinterpret_cast<UiaAdapter*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self) {
            if (message == WM_GETOBJECT) {
                LRESULT result = 0;
                self->on_get_object(lparam, wparam, &result);
                if (result != 0) {
                    return result;
                }
            }
            if (self->original_proc_) {
                return CallWindowProcW(self->original_proc_, window, message, wparam, lparam);
            }
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }

    HWND window_;
    WNDPROC original_proc_ = nullptr;
    RootProvider* root_ = nullptr;
    std::mutex tree_mutex_;
    std::shared_ptr<const AccessTree> tree_;
    std::mutex providers_mutex_;
    std::unordered_map<std::uint64_t, NodeProvider*> providers_;
    std::mutex requests_mutex_;
    std::vector<std::pair<Id, Action>> requests_;
    std::atomic<bool> active_{false};
    std::uint64_t last_structure_ = 0;
    Id last_focus_;

    static std::uint64_t structure_hash(const AccessTree& tree) {
        std::uint64_t hash = 1469598103934665603ULL;
        for (const AccessNode& node : tree.nodes) {
            hash ^= node.id.value;
            hash *= 1099511628211ULL;
        }
        return hash;
    }
};

}  // namespace

std::unique_ptr<AccessAdapter> make_uia_adapter(void* native_window) {
    if (!native_window) {
        return nullptr;
    }
    return std::make_unique<UiaAdapter>(static_cast<HWND>(native_window));
}

#else

std::unique_ptr<AccessAdapter> make_uia_adapter(void* native_window) {
    (void)native_window;
    return nullptr;
}

#endif

}  // namespace fluido
