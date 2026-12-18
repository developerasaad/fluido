// NSAccessibility adapter (macOS): exposes the Fluido accessibility tree
// through AppKit accessibility elements.
//
// The elements hang under the window's content view (SDL's view); every
// node is an NSAccessibilityElement subclass whose role, label, value,
// frame and children follow the tree, and whose actions turn into
// `Event::Access` requests the host picks up. Screen coordinates are
// computed from the live window through AppKit itself. This file is
// compiled with ARC; the element array is the strong owner, the id map
// only points into it.

#include "accessibility/access_adapter.hpp"

#include <fluido/context.hpp>

#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__APPLE__)

#import <AppKit/AppKit.h>

namespace fluido {

class NsAdapter;

namespace {

const AccessNode* ns_find(const AccessTree& tree, const Id& id);

// Role names as AppKit knows them.
NSString* ns_role(const AccessNode& node) {
    if (node.id == root_id()) {
        return NSAccessibilityWindowRole;
    }
    switch (node.group) {
        case AccessGroup::Window: return NSAccessibilityGroupRole;
        case AccessGroup::Dialog: return NSAccessibilityWindowRole;
        case AccessGroup::Alert: return NSAccessibilityGroupRole;
        case AccessGroup::Tooltip: return NSAccessibilityHelpTagRole;
        case AccessGroup::Group: break;
    }
    switch (node.role) {
        case Role::Button: return NSAccessibilityButtonRole;
        case Role::Link: return NSAccessibilityLinkRole;
        case Role::CheckBox: return NSAccessibilityCheckBoxRole;
        case Role::Switch: return NSAccessibilitySwitchRole;
        case Role::RadioButton: return NSAccessibilityRadioButtonRole;
        case Role::Slider: return NSAccessibilitySliderRole;
        case Role::SpinButton: return NSAccessibilityIncrementorRole;
        case Role::TextInput:
        case Role::SearchInput: return NSAccessibilityTextFieldRole;
        case Role::MultilineTextInput: return NSAccessibilityTextAreaRole;
        case Role::PasswordInput: return NSAccessibilitySecureTextFieldRole;
        case Role::Label: return NSAccessibilityStaticTextRole;
        case Role::Heading: return NSAccessibilityStaticTextRole;
        case Role::Tab: return NSAccessibilityRadioButtonRole;
        case Role::TabList: return NSAccessibilityTabGroupRole;
        case Role::MenuItem: return NSAccessibilityMenuItemRole;
        case Role::ComboBox: return NSAccessibilityPopUpButtonRole;
        case Role::ProgressIndicator: return NSAccessibilityProgressIndicatorRole;
        case Role::Meter: return NSAccessibilityLevelIndicatorRole;
        case Role::Image: return NSAccessibilityImageRole;
        case Role::ColorWell: return NSAccessibilityColorWellRole;
        case Role::ScrollView: return NSAccessibilityScrollAreaRole;
        case Role::List: return NSAccessibilityListRole;
        case Role::ListItem: return NSAccessibilityGroupRole;
        case Role::Group: return NSAccessibilityGroupRole;
    }
    return NSAccessibilityGroupRole;
}

// One node as an AppKit accessibility element. The actions are overridden
// methods, so the element carries its own node id.
@interface FluidoElement : NSAccessibilityElement
@property (assign) fluido::NsAdapter* adapter;
@property (assign) std::uint64_t nodeId;
@end

@implementation FluidoElement

- (NSArray*)accessibilityActions {
    if (!self.adapter) {
        return @[];
    }
    const std::shared_ptr<const AccessTree> tree = self.adapter->snapshot();
    const AccessNode* node = tree ? ns_find(*tree, Id(self.nodeId)) : nullptr;
    if (!node) {
        return @[];
    }
    NSMutableArray<NSString*>* actions = [NSMutableArray array];
    if (node->action_click) {
        [actions addObject:NSAccessibilityPressAction];
    }
    if (node->action_focus) {
        [actions addObject:NSAccessibilityFocusAction];
    }
    if (node->action_increment) {
        [actions addObject:NSAccessibilityIncrementAction];
        [actions addObject:NSAccessibilityDecrementAction];
    }
    return actions;
}

- (BOOL)accessibilityPerformPress {
    if (self.adapter) {
        self.adapter->request(Id(self.nodeId), Action::click());
    }
    return YES;
}

- (BOOL)accessibilityPerformIncrement {
    if (self.adapter) {
        self.adapter->request(Id(self.nodeId), Action::increment());
    }
    return YES;
}

- (BOOL)accessibilityPerformDecrement {
    if (self.adapter) {
        self.adapter->request(Id(self.nodeId), Action::decrement());
    }
    return YES;
}

- (void)setAccessibilityFocused:(BOOL)focused {
    if (self.adapter && focused) {
        self.adapter->request(Id(self.nodeId), Action::focus());
    }
    // The focused state itself is reported from the tree.
}

- (void)setAccessibilityValue:(id)value {
    if (!self.adapter || !value) {
        return;
    }
    const std::shared_ptr<const AccessTree> tree = self.adapter->snapshot();
    const AccessNode* node = tree ? ns_find(*tree, Id(self.nodeId)) : nullptr;
    if (!node) {
        return;
    }
    if (node->numeric) {
        self.adapter->request(Id(self.nodeId), Action::set_number([value doubleValue]));
    } else if ([value isKindOfClass:[NSString class]]) {
        const char* text = [value UTF8String];
        self.adapter->request(Id(self.nodeId), Action::set_value(text ? text : ""));
    }
}

@end

const AccessNode* ns_find(const AccessTree& tree, const Id& id) {
    for (const AccessNode& node : tree.nodes) {
        if (node.id == id) {
            return &node;
        }
    }
    return nullptr;
}

class NsAdapter final : public AccessAdapter {
  public:
    explicit NsAdapter(NSWindow* window)
        : window_(window), view_([window contentView]), owned_([NSMutableArray array]) {}

    bool poll(std::vector<Event>& events) override {
        for (const auto& [id, action] : requests_) {
            events.push_back(Event::access(id, action));
        }
        requests_.clear();
        // VoiceOver running is what tells us to build the tree. Reading it
        // through KVC also works where the header property lags.
        const bool voice_over =
            [[[NSWorkspace sharedWorkspace] valueForKey:@"voiceOverEnabled"] boolValue];
        return voice_over;
    }

    void update(const AccessTree& tree) override {
        {
            std::lock_guard<std::mutex> lock(tree_mutex_);
            tree_ = std::make_shared<const AccessTree>(tree);
        }
        rebuild();
    }

    void request(const Id& id, const Action& action) {
        requests_.emplace_back(id, action);
    }

    std::shared_ptr<const AccessTree> snapshot() const {
        std::lock_guard<std::mutex> lock(tree_mutex_);
        return tree_;
    }

  private:
    FluidoElement* element_of(const Id& id) const {
        const auto it = elements_.find(id.value);
        return it == elements_.end() ? nullptr : it->second;
    }

    void rebuild() {
        if (!view_ || !tree_) {
            return;
        }
        // Build (or refresh) one element per node; the strong owner is the
        // array, the map points into it.
        NSMutableArray<FluidoElement*>* owned = [NSMutableArray array];
        std::unordered_map<std::uint64_t, __unsafe_unretained FluidoElement*> next;
        for (const AccessNode& node : tree_->nodes) {
            FluidoElement* element = element_of(node.id);
            if (!element) {
                element = [[FluidoElement alloc] init];
                element.adapter = this;
                element.nodeId = node.id.value;
            }
            [owned addObject:element];
            next.emplace(node.id.value, element);
        }
        owned_ = owned;
        elements_ = std::move(next);
        for (const AccessNode& node : tree_->nodes) {
            FluidoElement* element = element_of(node.id);
            [element setAccessibilityRole:ns_role(node)];
            const std::string& label =
                node.id == root_id() ? tree_->title : node.label;
            if (!label.empty()) {
                [element setAccessibilityLabel:[NSString stringWithUTF8String:label.c_str()]];
            }
            if (node.numeric) {
                [element setAccessibilityValue:@(node.numeric->value)];
            } else if (!node.value.empty()) {
                [element setAccessibilityValue:[NSString stringWithUTF8String:node.value.c_str()]];
            }
            [element setAccessibilityFrame:frame_in_screen(node)];
            NSMutableArray<FluidoElement*>* children = [NSMutableArray array];
            for (const Id& child : node.children) {
                if (FluidoElement* child_element = element_of(child)) {
                    [children addObject:child_element];
                }
            }
            [element setAccessibilityChildren:children];
            // The focused state, from the tree.
            [element setAccessibilityFocused:(tree_->focus == node.id) ? YES : NO];
        }
        // The root element hangs under the content view.
        if (FluidoElement* root = element_of(root_id())) {
            [view_ setAccessibilityChildren:@[root]];
            children_installed_ = true;
            // Announce a layout change once, when the node set changed.
            std::uint64_t hash = 1469598103934665603ULL;
            for (const AccessNode& node : tree_->nodes) {
                hash ^= node.id.value;
                hash *= 1099511628211ULL;
            }
            if (hash != last_structure_) {
                last_structure_ = hash;
                NSAccessibilityPostNotification(
                    root, NSAccessibilityLayoutChangedNotification);
            }
        }
    }

    NSRect frame_in_screen(const AccessNode& node) {
        // AppKit wants screen coordinates in points; the window knows
        // where it is. The tree measures from the window's top left,
        // AppKit from the bottom left.
        const Rect& r = node.rect;
        NSRect window_rect = NSMakeRect(r.min.x, r.min.y, r.width(), r.height());
        if (!view_) {
            return window_rect;
        }
        const NSRect bounds = [view_ bounds];
        NSRect flipped = window_rect;
        flipped.origin.y = NSMaxY(bounds) - NSMaxY(window_rect);
        const NSRect in_window = [view_ convertRect:flipped toView:nil];
        return [window_ convertRectToScreen:in_window];
    }

    NSWindow* window_ = nullptr;
    NSView* view_ = nullptr;
    std::mutex tree_mutex_;
    std::shared_ptr<const AccessTree> tree_;
    NSMutableArray<FluidoElement*>* owned_ = nil;
    std::unordered_map<std::uint64_t, __unsafe_unretained FluidoElement*> elements_;
    bool children_installed_ = false;
    std::vector<std::pair<Id, Action>> requests_;
    std::uint64_t last_structure_ = 0;
};

}  // namespace

std::unique_ptr<AccessAdapter> make_nsaccessibility_adapter(void* native_window) {
    if (!native_window) {
        return nullptr;
    }
    NSWindow* window = static_cast<NSWindow*>(native_window);
    return std::make_unique<NsAdapter>(window);
}

#else

std::unique_ptr<AccessAdapter> make_nsaccessibility_adapter(void* native_window) {
    (void)native_window;
    return nullptr;
}

#endif

}  // namespace fluido
