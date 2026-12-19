#include <postscript/output.hpp>
#include <postscript/session.hpp>

#undef NDEBUG
#include <cassert>
#include <stdexcept>

using namespace quoinstone::postscript;

int main() {
    PageCollector empty(0);
    try {
        empty.write_page(RecordedPage{});
        assert(false);
    } catch (const std::length_error&) {}
    assert(empty.pages().empty());

    PageCollector collector(2);
    RecordedPage page;
    page.metadata["label"].value = std::string("original");
    collector.write_page(page);
    page.metadata["label"].value = std::string("changed");
    assert(std::get<std::string>(collector.pages()[0].metadata.at("label").value) == "original");
    collector.write_page(page);
    try {
        collector.write_page(page);
        assert(false);
    } catch (const std::length_error&) {}
    assert(collector.pages().size() == 2 && collector.max_pages() == 2);
    auto pages = collector.take_pages();
    assert(pages.size() == 2 && collector.pages().empty());
    collector.write_page(page);
    collector.clear();
    assert(collector.pages().empty() && pages.size() == 2);

    Session session({1024, nullptr, &collector});
    auto result = session.evaluate("showpage showpage");
    assert(result.error.empty() && collector.pages().size() == 2);
    collector.clear();
    result = session.evaluate("showpage unknown_operator");
    assert(result.error == "undefined" && collector.pages().size() == 1);
    try {
        session.evaluate("showpage showpage");
        assert(false);
    } catch (const std::length_error&) {}
    assert(collector.pages().size() == 2);
    collector.clear();
    result = session.evaluate("showpage");
    assert(result.error.empty() && collector.pages().size() == 1);
}
