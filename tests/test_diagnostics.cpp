#include "common/diagnostics.h"
#include "common/result.h"

#include <doctest.h>

using namespace codlustrator;

TEST_CASE("Diagnostics formats errors, warnings, and notes with file:line:col") {
    Diagnostics diags;
    CHECK(diags.empty());
    CHECK_FALSE(diags.has_errors());

    diags.add_error("E103", "duplicate key 'fill'", SourceSpan{"art/main.toon", 12, 5, 4},
                    {DiagnosticNote{"first defined here", SourceSpan{"art/main.toon", 4, 5, 4}}});
    diags.add_warning("W100", "system font used", SourceSpan{"fonts/type.toon", 3, 1, 7});

    CHECK(diags.has_errors());
    CHECK(diags.error_count() == 1);
    CHECK(diags.warning_count() == 1);
    CHECK(diags.size() == 2);

    const std::string formatted = diags.format_all();
    CHECK(formatted ==
          "art/main.toon:12:5: error[E103]: duplicate key 'fill'\n"
          "  art/main.toon:4:5: note: first defined here\n"
          "fonts/type.toon:3:1: warning[W100]: system font used");
}

TEST_CASE("Result<T> supports ok, ok-with-warnings, and err states") {
    Diagnostics warn;
    warn.add_warning("W001", "minor warning", SourceSpan{"a.toon", 1, 1, 1});

    auto r_ok = Result<int>::ok(42, std::move(warn));
    CHECK(r_ok.has_value());
    CHECK(r_ok.ok());
    CHECK(r_ok.value() == 42);
    CHECK(r_ok.diagnostics().warning_count() == 1);

    auto r_err = Result<int>::err("E001", "bad input", SourceSpan{"a.toon", 2, 3, 1});
    CHECK_FALSE(r_err.has_value());
    CHECK_FALSE(r_err.ok());
    CHECK(r_err.diagnostics().has_errors());
    CHECK(r_err.diagnostics().error_count() == 1);
}

TEST_CASE("Diagnostics::format_all deduplicates identical diagnostics with repeat count") {
    Diagnostics diags;
    const SourceSpan sp{"art/comp.toon", 10, 3, 2};
    for (int i = 0; i < 4; ++i) {
        diags.add_warning("W310", "system font 'P052' is not portable", sp);
    }
    diags.add_error("E301", "unknown variable '$d'", SourceSpan{"art/comp.toon", 15, 10, 2});
    diags.add_error("E301", "unknown variable '$d'", SourceSpan{"art/comp.toon", 15, 10, 2});

    CHECK(diags.warning_count() == 4);
    CHECK(diags.error_count() == 2);
    CHECK(diags.format_all() ==
          "art/comp.toon:10:3: warning[W310]: system font 'P052' is not portable (repeated 4x)\n"
          "art/comp.toon:15:10: error[E301]: unknown variable '$d' (repeated 2x)");
}
