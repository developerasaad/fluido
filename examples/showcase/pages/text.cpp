// Port of pages/text.rs.

#include "pages.hpp"

#include <fluido/widgets/text_edit.hpp>

namespace fluido::showcase {

void show_text(PagesState::Text& state, Ui& ui) {
    page_section(ui, "Search", [&](Ui& s) { s.search_field(&state.query, "Search"); });

    page_section(ui, "One line", [&](Ui& s) {
        hint(s, "Ctrl+Z undoes a word at a time. Input methods show their text at the caret.");
        TextEdit name(&state.name);
        name.set_hint("Name").set_icon(Icon::User);
        s.add(name);
        TextEdit password(&state.password);
        password.set_hint("Password").password().set_icon(Icon::Eye);
        s.add(password);
    });

    page_section(ui, "Several lines", [&](Ui& s) {
        TextEdit notes(&state.notes);
        notes.set_hint("Notes").set_rows(5);
        s.add(notes);
    });

    page_section(ui, "Text styles", [&](Ui& s) {
        s.heading("Heading");
        s.subheading("Subheading");
        s.strong("Strong");
        s.label(
            "Body text in the interface font of the platform. It wraps and shapes any "
            "script: \xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7, \xe4\xbd\xa0\xe5\xa5\xbd, "
            "\xe0\xa4\xa8\xe0\xa4\xae\xe0\xa4\xb8\xe0\xa5\x8d\xe0\xa4\xa4\xe0\xa5\x87, "
            "\xf0\x9f\x91\x8b\xf0\x9f\x8f\xbd");
        s.secondary("Secondary");
        s.caption("Caption");
    });
}

}  // namespace fluido::showcase
