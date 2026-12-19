#pragma once
#include "Common.hpp"
#include <deque>
#include <iterator>
#include <type_traits>

namespace firestone::front {
// Describe a foreign node without children; enumerate its children in source order.
template <class T, class Describe, class Children>
Node adapt(const T &root, Describe describe, Children children, Limits limits = {}) {
    using std::begin;
    using std::end;
    using Range = decltype(children(root));
    using RangeRef = std::remove_reference_t<Range> &;
    using Iterator = std::decay_t<decltype(begin(std::declval<RangeRef>()))>;
    using Sentinel = std::decay_t<decltype(end(std::declval<RangeRef>()))>;
    using Element = decltype(*std::declval<Iterator &>());
    using ElementRef = std::remove_reference_t<Element> &;
    // A reference-binding conversion can borrow the element. A conversion
    // that produces a temporary T must keep it alive for the entire descent.
    using Source = std::conditional_t<std::is_convertible_v<ElementRef, const volatile T &>, const T &, T>;
    struct Child {
        Element element;
        Source source;

        explicit Child(Iterator &it) : element(*it), source(element) {}
    };
    struct Frame {
        Range range;
        Iterator next;
        Sentinel end_it;
        Node &output;
        std::optional<Child> child;

        Frame(Children &children, const T &source, Node &output)
            : range(children(source)), next(begin(range)), end_it(end(range)), output(output) {}
    };

    detail::Budget budget{limits};
    auto describe_at = [&](const T &source, Id depth) -> Node {
        budget.visit(depth);
        Node node = describe(source);
        if (!node.children.empty())
            throw std::invalid_argument("adapter description must not contain children");
        return node;
    };

    Node result = describe_at(root, 0);
    // Range objects, their iterators and yielded children must stay in place
    // while descendant frames are using them.
    struct Stack {
        std::deque<Frame> frames;

        ~Stack() {
            // Descendant ranges may borrow their source from a parent frame.
            while (!frames.empty())
                frames.pop_back();
        }
    } work;
    auto &stack = work.frames;
    stack.emplace_back(children, root, result);
    while (!stack.empty()) {
        Frame &frame = stack.back();
        if (frame.child) {
            frame.child.reset();
            ++frame.next;
        }
        if (frame.next != frame.end_it) {
            const T &source = frame.child.emplace(frame.next).source;
            frame.output.children.push_back(describe_at(source, stack.size()));
            stack.emplace_back(children, source, frame.output.children.back());
        } else {
            stack.pop_back();
        }
    }
    return result;
}
} // namespace firestone::front
