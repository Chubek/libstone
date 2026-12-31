// router.cpp
#include "domhttp/router.h"

#include <cctype>
#include <regex>
#include <stdexcept>
#include <unordered_set>

#ifdef DOMHTTP_HAVE_RE2
#include <re2/re2.h>
#endif

namespace domhttp {

namespace {

std::string upper_method(std::string_view method) {
    std::string result(method);
    for (char& c : result) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return result;
}

bool is_http_token(std::string_view value) {
    if (value.empty()) return false;
    for (const unsigned char character : value) {
        if (std::isalnum(character) || character == '!' || character == '#' ||
            character == '$' || character == '%' || character == '&' ||
            character == '\'' || character == '*' || character == '+' ||
            character == '-' || character == '.' || character == '^' ||
            character == '_' || character == '`' || character == '|' ||
            character == '~') {
            continue;
        }
        return false;
    }
    return true;
}

bool is_parameter_character(char character) {
    const auto unsigned_character = static_cast<unsigned char>(character);
    return std::isalnum(unsigned_character) || character == '_';
}

void append_literal(std::string& out, char c) {
    constexpr std::string_view regex_chars = R"(\.^$|()[]{}+?)";
    if (regex_chars.find(c) != std::string_view::npos) {
        out.push_back('\\');
    }
    out.push_back(c);
}

std::pair<std::string, std::vector<std::string>> compile_pattern(std::string_view pattern);

} // namespace

void Router::add(std::string_view pattern, std::string_view method, HandlerFunc handler) {
    if (pattern.empty() || pattern.front() != '/') {
        throw std::invalid_argument("DomHTTP route patterns must be non-empty absolute paths");
    }
    if (!is_http_token(method)) {
        throw std::invalid_argument("DomHTTP route method must be a valid HTTP token");
    }
    if (!handler) {
        throw std::invalid_argument("DomHTTP route handler must not be empty");
    }

    auto [regex, names] = compile_pattern(pattern);
    CompiledRoute entry{{{}, upper_method(method), std::move(handler), std::move(names)}, {}};
#ifdef DOMHTTP_HAVE_RE2
    auto safe = std::make_shared<re2::RE2>(regex);
    if (!safe->ok()) {
        throw std::invalid_argument("invalid DomHTTP route pattern: " + std::string(pattern));
    }
    entry.safe_pattern = std::move(safe);
#else
    entry.route.pattern = std::regex(regex);
#endif
    entries_.emplace_back(std::move(entry));
}

void Router::get(std::string_view pattern, HandlerFunc handler) {
    add(pattern, "GET", std::move(handler));
}

void Router::post(std::string_view pattern, HandlerFunc handler) {
    add(pattern, "POST", std::move(handler));
}

void Router::put(std::string_view pattern, HandlerFunc handler) {
    add(pattern, "PUT", std::move(handler));
}

void Router::patch(std::string_view pattern, HandlerFunc handler) {
    add(pattern, "PATCH", std::move(handler));
}

void Router::del(std::string_view pattern, HandlerFunc handler) {
    add(pattern, "DELETE", std::move(handler));
}

void Router::options(std::string_view pattern, HandlerFunc handler) {
    add(pattern, "OPTIONS", std::move(handler));
}

void Router::use(MiddlewareFunc middleware) {
    if (!middleware) {
        throw std::invalid_argument("DomHTTP middleware must not be empty");
    }

    around([middleware = std::move(middleware)](const Request& req, const NextFunc& next) {
        if (auto result = middleware(req)) return result;
        return next(req);
    });
}

void Router::around(AroundMiddlewareFunc middleware) {
    if (!middleware) {
        throw std::invalid_argument("DomHTTP middleware must not be empty");
    }
    middlewares_.push_back(std::move(middleware));
}

void Router::mount(std::string_view prefix, Router child) {
    if (prefix.empty() || prefix.front() != '/' ||
        prefix.find_first_of("?#") != std::string_view::npos) {
        throw std::invalid_argument("DomHTTP mount prefixes must be absolute paths");
    }
    while (prefix.size() > 1 && prefix.back() == '/') {
        prefix.remove_suffix(1);
    }
    entries_.emplace_back(Mount{std::string(prefix),
                               std::make_shared<const Router>(std::move(child))});
}

std::optional<Response> Router::dispatch(const Request& req) const {
    return dispatch_from(req, 0);
}

std::optional<Response> Router::dispatch_from(const Request& req, size_t middleware_index) const {
    if (middleware_index == middlewares_.size()) return dispatch_entries(req);

    const NextFunc next = [this, middleware_index](const Request& next_request) {
        return dispatch_from(next_request, middleware_index + 1);
    };
    return middlewares_[middleware_index](req, next);
}

std::optional<Response> Router::dispatch_entries(const Request& req) const {
    const auto method = upper_method(req.method);
    const auto fallback_method = method == "HEAD" ? "GET" : method;
    for (const auto& entry : entries_) {
        if (const auto* mount = std::get_if<Mount>(&entry)) {
            std::string_view path(req.path);
            if (path.compare(0, mount->prefix.size(), mount->prefix) != 0) continue;

            if (mount->prefix == "/") {
                if (auto result = mount->child->dispatch(req)) return result;
            } else {
                path.remove_prefix(mount->prefix.size());
                if (!path.empty() && path.front() != '/') continue;

                Request child_request = req;
                child_request.path = path.empty() ? "/" : path;
                if (auto result = mount->child->dispatch(child_request)) return result;
            }
            continue;
        }

        const auto& compiled = std::get<CompiledRoute>(entry);
        const auto& route = compiled.route;
        if (route.method != method && route.method != fallback_method) continue;
#ifdef DOMHTTP_HAVE_RE2
        const auto* safe_pattern = static_cast<const re2::RE2*>(compiled.safe_pattern.get());
        std::vector<re2::StringPiece> captures(route.param_names.size() + 1);
        if (safe_pattern->Match(req.path, 0, req.path.size(), re2::RE2::ANCHOR_BOTH,
                                captures.data(), static_cast<int>(captures.size()))) {
            Request mut_req = req;
            for (size_t i = 0; i < route.param_names.size() && i + 1 < captures.size(); ++i) {
                if (captures[i + 1].data() != nullptr) {
                    mut_req.route_params[route.param_names[i]] =
                        std::string(captures[i + 1].data(), captures[i + 1].size());
                }
            }
            return route.handler(mut_req);
        }
#else
        std::smatch match;
        if (std::regex_match(req.path, match, route.pattern)) {
            Request mut_req = req;
            for (size_t i = 0; i < route.param_names.size() && (i + 1) < match.size(); ++i) {
                mut_req.route_params[route.param_names[i]] = match[i + 1].str();
            }
            return route.handler(mut_req);
        }
#endif
    }
    return std::nullopt;
}

namespace {

std::pair<std::string, std::vector<std::string>> compile_pattern(std::string_view pattern) {
    std::string regex_str;
    std::vector<std::string> names;
    std::unordered_set<std::string> used_names;
    size_t splat_count = 0;
    regex_str.reserve(pattern.size() + 16);
    regex_str += '^';

    size_t i = 0;
    while (i < pattern.size()) {
        if (pattern[i] == ':' && (i == 0 || pattern[i - 1] != '\\')) {
            size_t start = i + 1;
            size_t end = start;
            while (end < pattern.size() && is_parameter_character(pattern[end])) {
                ++end;
            }
            if (end == start) {
                throw std::invalid_argument("DomHTTP route parameter name must not be empty");
            }
            std::string name(pattern.substr(start, end - start));
            if (!used_names.insert(name).second) {
                throw std::invalid_argument("DomHTTP route parameter names must be unique");
            }
            names.push_back(std::move(name));
            regex_str += "([^/]+)";
            i = end;
        } else if (pattern[i] == '*' && (i + 1 < pattern.size()) && pattern[i + 1] == '*') {
            std::string name = splat_count == 0 ? "splat" :
                                "splat_" + std::to_string(splat_count);
            ++splat_count;
            if (!used_names.insert(name).second) {
                throw std::invalid_argument("DomHTTP route parameter names must be unique");
            }
            names.push_back(std::move(name));
            regex_str += "(.*)";
            i += 2;
        } else if (pattern[i] == '*') {
            std::string name = splat_count == 0 ? "splat" :
                                "splat_" + std::to_string(splat_count);
            ++splat_count;
            if (!used_names.insert(name).second) {
                throw std::invalid_argument("DomHTTP route parameter names must be unique");
            }
            names.push_back(std::move(name));
            regex_str += "([^/]+)";
            i += 1;
        } else {
            append_literal(regex_str, pattern[i]);
            ++i;
        }
    }
    regex_str += '$';

    return {std::move(regex_str), std::move(names)};
}

} // namespace

} // namespace domhttp
