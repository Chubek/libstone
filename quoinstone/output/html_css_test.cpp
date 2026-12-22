#ifdef NDEBUG
#undef NDEBUG
#endif
#include "html_output.h"
#include "../core/page_builder.h"
#include <cassert>

int main() {
    quotex::HTMLOutput html;
    html.set_css_path("style\"&.css");
    html.begin_document("Document", quotex::PageSpec{});
    assert(html.buffer().find("href=\"style&quot;&amp;.css\"") != std::string::npos);
    html.set_xhtml(true);
    html.begin_document("Document", quotex::PageSpec{});
    assert(html.buffer().find("href=\"style&quot;&amp;.css\" />") != std::string::npos);
}
