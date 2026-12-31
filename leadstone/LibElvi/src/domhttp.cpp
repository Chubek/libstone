// domhttp.cpp — DomHTTP server implementation.
#include "domhttp/domhttp.h"
#include "domhttp/lua_runtime.h"
#include "program_file.h"
#ifdef LIBELVI_HAS_EXTENS1BL
#include "domhttp/extens1bl_runtime.h"
#endif
#include "http_transport.h"

#include <httplib.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#ifdef DOMHTTP_HAVE_ZSTD
#include <zstd.h>
#endif

#include <chrono>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace domhttp {

namespace {

void setup_logging(const LoggingConfig& cfg) {
    std::vector<spdlog::sink_ptr> sinks;
    sinks.push_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());
    if (!cfg.file.empty()) {
        sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(cfg.file, true));
    }
    auto logger = std::make_shared<spdlog::logger>("domhttp", sinks.begin(), sinks.end());
    spdlog::set_default_logger(std::move(logger));
    spdlog::set_level(spdlog::level::from_str(cfg.level));
}

std::string trim_leading_slash(std::string_view path) {
    while (!path.empty() && path.front() == '/') path.remove_prefix(1);
    return std::string(path);
}

bool equal_fold(std::string_view lhs, std::string_view rhs) {
    if (lhs.size() != rhs.size()) return false;
    for (size_t index = 0; index < lhs.size(); ++index) {
        if (std::tolower(static_cast<unsigned char>(lhs[index])) !=
            std::tolower(static_cast<unsigned char>(rhs[index]))) {
            return false;
        }
    }
    return true;
}

std::string normalize_host(std::string_view host) {
    std::string result(host);
    if (const auto colon = result.find(':'); colon != std::string::npos) {
        result.resize(colon);
    }
    for (char& c : result) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return result;
}

void load_websites_from_dir(std::vector<WebsiteConfig>& websites, std::string_view dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::directory_iterator entries(fs::path(dir), ec);
    if (ec) {
        spdlog::debug("Websites directory not found: {}", dir);
        return;
    }
    std::vector<fs::path> manifests;
    for (const auto& entry : entries) {
        if (!entry.is_regular_file(ec)) continue;
        const auto extension = entry.path().extension().string();
        if (extension != ".toml" && extension != ".json") continue;
        manifests.push_back(entry.path());
    }
    std::sort(manifests.begin(), manifests.end());
    for (const auto& manifest : manifests) {
        auto website = WebsiteConfig::from_file(manifest.string());
        if (website) {
            websites.push_back(std::move(*website));
        }
    }
}

bool contains_token(std::string_view value, std::string_view token) {
    size_t start = 0;
    while (start < value.size()) {
        const auto end = value.find(',', start);
        const auto item = value.substr(start, end == std::string::npos
                                                  ? std::string::npos
                                                  : end - start);
        size_t first = 0;
        while (first < item.size() && std::isspace(static_cast<unsigned char>(item[first]))) ++first;
        size_t last = item.size();
        while (last > first && std::isspace(static_cast<unsigned char>(item[last - 1]))) --last;
        const auto parameter_start = item.find(';', first);
        size_t encoding_end = parameter_start == std::string_view::npos
                                  ? last
                                  : parameter_start;
        while (encoding_end > first &&
               std::isspace(static_cast<unsigned char>(item[encoding_end - 1]))) {
            --encoding_end;
        }
        if (equal_fold(item.substr(first, encoding_end - first), token)) {
            bool disallowed = false;
            size_t parameter = parameter_start;
            while (parameter != std::string_view::npos && parameter < last) {
                ++parameter;
                while (parameter < last &&
                       std::isspace(static_cast<unsigned char>(item[parameter]))) {
                    ++parameter;
                }
                const auto next = item.find(';', parameter);
                const auto parameter_value = item.substr(
                    parameter, (next == std::string_view::npos ? last : next) - parameter);
                const auto equals = parameter_value.find('=');
                if (equals != std::string_view::npos &&
                    equal_fold(parameter_value.substr(0, equals), "q")) {
                    auto quality = parameter_value.substr(equals + 1);
                    while (!quality.empty() &&
                           std::isspace(static_cast<unsigned char>(quality.front()))) {
                        quality.remove_prefix(1);
                    }
                    while (!quality.empty() &&
                           std::isspace(static_cast<unsigned char>(quality.back()))) {
                        quality.remove_suffix(1);
                    }
                    if (quality == "0" || quality == "0.0" || quality == "0.00" ||
                        quality == "0.000") {
                        disallowed = true;
                    }
                }
                parameter = next;
            }
            if (!disallowed) return true;
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return false;
}

bool header_is(const std::unordered_map<std::string, std::string>& headers,
               std::string_view name,
               std::string& value) {
    for (const auto& [key, candidate] : headers) {
        if (key.size() != name.size()) continue;
        bool equal = true;
        for (size_t i = 0; i < key.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(key[i])) !=
                std::tolower(static_cast<unsigned char>(name[i]))) {
                equal = false;
                break;
            }
        }
        if (equal) {
            value = candidate;
            return true;
        }
    }
    return false;
}

std::string find_header(const std::unordered_map<std::string, std::string>& headers,
                        std::string_view name) {
    std::string value;
    header_is(headers, name, value);
    return value;
}

bool has_header(const std::unordered_map<std::string, std::string>& headers,
                std::string_view name) {
    std::string ignored;
    return header_is(headers, name, ignored);
}

bool is_valid_header_name(std::string_view name) {
    if (name.empty()) return false;
    for (const unsigned char character : name) {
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

bool is_valid_header_value(std::string_view value) {
    for (const unsigned char character : value) {
        if (character == '\t' || (character >= 0x20 && character != 0x7f)) continue;
        return false;
    }
    return true;
}

bool is_hop_by_hop_header(std::string_view name) {
    return equal_fold(name, "Connection") || equal_fold(name, "Keep-Alive") ||
           equal_fold(name, "TE") || equal_fold(name, "Trailer") ||
           equal_fold(name, "Transfer-Encoding") || equal_fold(name, "Upgrade");
}

bool is_path_within(const std::filesystem::path& root,
                    const std::filesystem::path& path) {
    std::error_code error;
    const auto relative = std::filesystem::relative(path, root, error);
    return !error && !relative.empty() && relative != ".." &&
           relative.string().rfind("../", 0) != 0;
}

bool compressible_content_type(std::string_view content_type) {
    return content_type.rfind("text/", 0) == 0 ||
           content_type.find("json") != std::string_view::npos ||
           content_type.find("javascript") != std::string_view::npos ||
           content_type.find("xml") != std::string_view::npos ||
           content_type.find("svg") != std::string_view::npos;
}

#ifdef DOMHTTP_HAVE_ZSTD
std::string zstd_compress(std::string_view input) {
    const size_t bound = ZSTD_compressBound(input.size());
    std::string output(bound, '\0');
    const size_t size = ZSTD_compress(output.data(), output.size(), input.data(), input.size(), 3);
    if (ZSTD_isError(size)) return {};
    output.resize(size);
    return output;
}
#endif

void copy_request(const httplib::Request& src, Request& dst) {
    dst.method = src.method;
    dst.path = src.path.empty() ? "/" : src.path;
    dst.body = src.body;
    dst.remote_addr = src.remote_addr;
    dst.remote_port = src.remote_port;
    for (const auto& header : src.headers) dst.headers[header.first] = header.second;
    for (const auto& param : src.params) dst.query_params[param.first] = param.second;
}

void copy_response(const Request& request,
                   const Response& src,
                   httplib::Response& dst,
                   bool compression_enabled) {
    dst.status = src.status >= 100 && src.status <= 599 ? src.status : 500;
    std::string content_type = find_header(src.headers, "Content-Type");
    if (content_type.empty() || !is_valid_header_value(content_type)) {
        content_type = "text/plain; charset=utf-8";
    }

    std::string body = src.body;
    const bool accepts_zstd = contains_token(find_header(request.headers, "Accept-Encoding"), "zstd");
    const bool already_encoded = has_header(src.headers, "Content-Encoding");
    bool compressed_payload = false;
    if (compression_enabled && accepts_zstd && !already_encoded && body.size() >= 256 &&
        compressible_content_type(content_type) && src.status >= 200 && src.status != 204 &&
        request.method != "HEAD") {
#ifdef DOMHTTP_HAVE_ZSTD
        if (auto compressed = zstd_compress(body); !compressed.empty() &&
            compressed.size() < body.size()) {
            body = std::move(compressed);
            compressed_payload = true;
        }
#endif
    }

    const auto body_length = body.size();
    dst.set_content(std::move(body), content_type);
    for (const auto& [key, value] : src.headers) {
        if (!is_valid_header_name(key) || !is_valid_header_value(value) ||
            equal_fold(key, "Content-Length") || equal_fold(key, "Content-Type") ||
            equal_fold(key, "Content-Encoding") ||
            (compressed_payload && equal_fold(key, "Vary")) ||
            is_hop_by_hop_header(key)) continue;
        dst.set_header(key, value);
    }
    if (compressed_payload) {
        dst.set_header("Content-Encoding", "zstd");
        const auto vary = find_header(src.headers, "Vary");
        dst.set_header("Vary", vary.empty() || !is_valid_header_value(vary)
                                   ? "Accept-Encoding"
                                   : contains_token(vary, "Accept-Encoding")
                                         ? vary : vary + ", Accept-Encoding");
    } else if (const auto encoding = find_header(src.headers, "Content-Encoding");
               !encoding.empty() && is_valid_header_value(encoding)) {
        dst.set_header("Content-Encoding", encoding);
    }
    if ((src.status >= 100 && src.status < 200) || src.status == 204 ||
        src.status == 304 || request.method == "HEAD") {
        dst.body.clear();
        if (request.method == "HEAD" && src.status >= 200 && src.status != 204 &&
            src.status != 304) {
            dst.set_header("Content-Length", std::to_string(body_length));
        }
    }
}

// cpp-httplib still owns the TLS loop and worker pool. Check stop requests
// on its listener thread both when idle and under a steady stream of accepts.
class TlsTaskQueue final : public httplib::TaskQueue {
public:
    TlsTaskQueue(size_t threads, httplib::Server& server,
                 const std::atomic<detail::ServerState>& state)
        : pool_(threads, threads * 2), server_(server), state_(state) {}

    bool enqueue(std::function<void()> job) override {
        on_idle();
        return state_.load() != detail::ServerState::stopping && pool_.enqueue(std::move(job));
    }

    void shutdown() override { pool_.shutdown(); }

    void on_idle() override {
        if (state_.load() == detail::ServerState::stopping) server_.stop();
    }

private:
    httplib::ThreadPool pool_;
    httplib::Server& server_;
    const std::atomic<detail::ServerState>& state_;
};

} // namespace

struct DomHTTP::Impl {
    std::atomic<detail::ServerState> state{detail::ServerState::idle};
    std::atomic<uint16_t> port{0};
};

const WebsiteConfig* DomHTTP::find_website(const Request& req) const {
    const auto host = req.header("Host");
    if (!host) return nullptr;
    const auto normalized = normalize_host(*host);
    if (normalized.empty()) return nullptr;
    const WebsiteConfig* fallback = nullptr;
    for (const auto& website : config_.websites) {
        if (website.host.empty() || website.host == "*") {
            if (!fallback) fallback = &website;
            continue;
        }
        if (normalize_host(website.host) == normalized) return &website;
    }
    return fallback;
}

DomHTTP::DomHTTP(DomHttpConfig config)
    : config_(std::move(config)),
      templates_(config_.static_files.template_directory),
      impl_(std::make_unique<Impl>()) {
    setup_logging(config_.logging);
    validate_tls_config();

    auto lua = std::make_unique<LuaRuntime>();
    lua->set_template_engine(&templates_);
    runtimes_.push_back(std::move(lua));

#ifdef LIBELVI_HAS_EXTENS1BL
    for (auto language : {Extens1blLanguage::ccamr, Extens1blLanguage::lazuli,
                          Extens1blLanguage::xtl}) {
        auto runtime = std::make_unique<Extens1blRuntime>(language);
        if (runtime->available()) add_runtime(std::move(runtime));
    }
#endif

    if (!config_.programs.directory.empty()) {
        load_programs_from_dir(config_.programs.directory);
    }
    if (!config_.websites_directory.empty()) {
        load_websites_from_dir(config_.websites, config_.websites_directory);
    }
    spdlog::info("DomHTTP server initialized");
}

DomHTTP::~DomHTTP() = default;

void DomHTTP::validate_tls_config() const {
    if (config_.tls.enabled && (config_.tls.cert_file.empty() || config_.tls.key_file.empty())) {
        throw std::invalid_argument("TLS is enabled but certificate or private key is missing");
    }
}

void DomHTTP::add_route(std::string_view pattern, std::string_view method, HandlerFunc handler) {
    router_.add(pattern, method, std::move(handler));
}

void DomHTTP::get(std::string_view pattern, HandlerFunc handler) {
    router_.get(pattern, std::move(handler));
}

void DomHTTP::post(std::string_view pattern, HandlerFunc handler) {
    router_.post(pattern, std::move(handler));
}

void DomHTTP::put(std::string_view pattern, HandlerFunc handler) {
    router_.put(pattern, std::move(handler));
}

void DomHTTP::patch(std::string_view pattern, HandlerFunc handler) {
    router_.patch(pattern, std::move(handler));
}

void DomHTTP::del(std::string_view pattern, HandlerFunc handler) {
    router_.del(pattern, std::move(handler));
}

void DomHTTP::options(std::string_view pattern, HandlerFunc handler) {
    router_.options(pattern, std::move(handler));
}

void DomHTTP::use(MiddlewareFunc middleware) {
    router_.use(std::move(middleware));
}

void DomHTTP::add_runtime(RuntimePtr runtime) {
    if (!runtime) {
        spdlog::warn("Ignoring null DomHTTP runtime");
        return;
    }
    const auto runtime_name = runtime->name();
    if (runtime_name.empty()) {
        spdlog::warn("Ignoring DomHTTP runtime without a name");
        return;
    }
    if (std::any_of(runtimes_.begin(), runtimes_.end(), [&](const auto& candidate) {
            return candidate->name() == runtime_name;
        })) {
        spdlog::warn("Ignoring duplicate '{}' DomHTTP runtime", runtime_name);
        return;
    }
    if (auto* lua = dynamic_cast<LuaRuntime*>(runtime.get())) {
        lua->set_template_engine(&templates_);
    }
    spdlog::info("Registered '{}' runtime", runtime_name);
    runtimes_.push_back(std::move(runtime));
}

void DomHTTP::load_program(std::string_view name, std::string_view runtime,
                           std::string_view source) {
    if (runtime.empty()) runtime = config_.programs.default_runtime;
    for (auto& candidate : runtimes_) {
        if (candidate->name() == runtime) {
            if (!candidate->load_program(name, source)) {
                spdlog::warn("Program '{}' failed to load in runtime '{}'", name, runtime);
            }
            return;
        }
    }
    spdlog::warn("Runtime '{}' not found for program '{}'", runtime, name);
}

void DomHTTP::load_programs_from_dir(std::string_view dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::directory_iterator entries(fs::path(dir), ec);
    if (ec) {
        spdlog::warn("Programs directory not found: {}", dir);
        return;
    }
    for (const auto& entry : entries) {
        if (!entry.is_regular_file(ec)) continue;
        const auto runtime = detail::program_file_runtime(entry.path());
        if (runtime.empty()) {
            spdlog::debug("Skipping unsupported program file: {}", entry.path().string());
            continue;
        }
        std::ifstream file(entry.path(), std::ios::binary);
        if (!file) {
            spdlog::warn("Unable to read program '{}'", entry.path().string());
            continue;
        }
#ifdef LIBELVI_HAS_EXTENS1BL
        if (runtime != "lua") {
            std::string source(Extens1blRuntime::max_source_size + 1, '\0');
            file.read(source.data(), static_cast<std::streamsize>(source.size()));
            if (!file.eof() || file.bad()) {
                spdlog::warn("Unable to read or oversized program '{}'", entry.path().string());
                continue;
            }
            source.resize(static_cast<size_t>(file.gcount()));
            load_program(entry.path().stem().string(), runtime, source);
            continue;
        }
#endif
        std::ostringstream source;
        source << file.rdbuf();
        load_program(entry.path().stem().string(), runtime, source.str());
    }
}

void DomHTTP::enable_tls(std::string_view cert_file, std::string_view key_file) {
    if (cert_file.empty() || key_file.empty()) {
        throw std::invalid_argument("TLS is enabled but certificate or private key is missing");
    }
    config_.tls.enabled = true;
    config_.tls.cert_file = cert_file;
    config_.tls.key_file = key_file;
}

void DomHTTP::set_thread_count(size_t count) {
    config_.server.threads = count ? count : 1;
}

bool DomHTTP::serve_error_page(const Request& req, Response& res, int status,
                               const StaticFilesConfig& files,
                               const std::unordered_map<int, std::string>& error_pages) const {
    (void)req;
    const auto it = error_pages.find(status);
    if (it == error_pages.end() || it->second.empty()) return false;

    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path configured = fs::path(it->second);
    if (configured.is_absolute()) return false;
    const fs::path root = fs::weakly_canonical(fs::path(files.root), ec);
    if (ec || !fs::is_directory(root, ec)) return false;
    const fs::path candidate = fs::weakly_canonical(root / configured, ec);
    if (ec || !is_path_within(root, candidate) ||
        !fs::is_regular_file(candidate, ec)) return false;

    std::ifstream file(candidate, std::ios::binary | std::ios::ate);
    if (!file) return false;
    const auto end = file.tellg();
    if (end < 0) return false;
    std::string content(static_cast<size_t>(end), '\0');
    file.seekg(0, std::ios::beg);
    if (!content.empty() && !file.read(content.data(), static_cast<std::streamsize>(content.size()))) {
        return false;
    }

    auto mime = MimeDetector::detect_content(candidate.string(), content);
    res = Response::ok(std::move(content), std::move(mime));
    res.status = status;
    return true;
}

Response DomHTTP::handle_request(const Request& req) {
    const auto* website = find_website(req);
    const auto& files = website ? website->static_files : config_.static_files;
    static const std::unordered_map<int, std::string> empty_error_pages;
    const auto& error_pages = website ? website->error_pages : empty_error_pages;

    const auto finalize = [&](Response response) {
        if (response.status >= 400) {
            serve_error_page(req, response, response.status, files, error_pages);
        }
        return response;
    };

    if (auto routed = router_.dispatch(req)) return finalize(*routed);

    // A loaded program named "hello" handles /hello (and "hello.lua" if a
    // caller registered that name), while an explicitly registered path still
    // works unchanged.
    std::vector<std::string> candidates{req.path};
    const auto route_name = trim_leading_slash(req.path);
    if (!route_name.empty()) {
        candidates.push_back(route_name);
        if (const auto slash = route_name.find('/'); slash != std::string::npos) {
            candidates.push_back(route_name.substr(0, slash));
        }
    }
    for (const auto& candidate : candidates) {
        for (auto& runtime : runtimes_) {
            if (runtime->has_program(candidate)) {
                if (auto response = runtime->execute(candidate, req)) return finalize(*response);
            }
        }
    }

    if (files.enabled && (req.method == "GET" || req.method == "HEAD")) {
        Response response;
        serve_static_file(req, response, files);
        if (response.status != 404) {
            return finalize(response);
        }
    }
    Response response = Response::not_found();
    return finalize(response);
}

void DomHTTP::serve_static_file(const Request& req, Response& res, const StaticFilesConfig& files) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(fs::path(files.root), ec);
    if (ec || !fs::is_directory(root, ec)) {
        res = Response::not_found();
        return;
    }

    fs::path relative = fs::path(trim_leading_slash(req.path));
    if (relative.empty() || req.path == "/" ||
        (!req.path.empty() && req.path.back() == '/')) {
        relative /= files.index;
    }
    if (relative.is_absolute()) {
        res = Response::error(403, "Forbidden");
        return;
    }
    const fs::path full_path = fs::weakly_canonical(root / relative, ec);
    if (ec) {
        res = Response::not_found();
        return;
    }
    if (!is_path_within(root, full_path)) {
        res = Response::error(403, "Forbidden");
        return;
    }
    if (!fs::is_regular_file(full_path, ec)) {
        res = Response::not_found();
        return;
    }

    std::ifstream file(full_path, std::ios::binary | std::ios::ate);
    if (!file) {
        res = Response::not_found();
        return;
    }
    const auto end = file.tellg();
    if (end < 0) {
        res = Response::error(500, "Unable to determine file size");
        return;
    }
    std::string content(static_cast<size_t>(end), '\0');
    file.seekg(0, std::ios::beg);
    if (!content.empty() && !file.read(content.data(), static_cast<std::streamsize>(content.size()))) {
        res = Response::error(500, "Unable to read static file");
        return;
    }

    const auto mime_type = MimeDetector::detect_content(full_path.string(), content);
    res = Response::ok(std::move(content), mime_type);
    if (!files.cache_control.empty()) {
        res.headers["Cache-Control"] = files.cache_control;
    }
    res.headers["Content-Length"] = std::to_string(res.body.size());
    const auto modified = fs::last_write_time(full_path, ec);
    if (!ec) {
        const auto stamp = modified.time_since_epoch().count();
        res.headers["ETag"] = "\"" + std::to_string(stamp) + "-" +
                              std::to_string(res.body.size()) + "\"";
    }
}

bool DomHTTP::serve() {
    using detail::ServerState;
    auto expected = ServerState::idle;
    if (!impl_->state.compare_exchange_strong(expected, ServerState::starting)) return false;
    struct ResetState {
        Impl& impl;
        ~ResetState() { impl.state.store(ServerState::idle); }
    } reset{*impl_};

    const detail::HttpHandler handler = [this](const httplib::Request& request,
                                               httplib::Response& response) {
        const auto started = std::chrono::steady_clock::now();
        Request dom_request;
        copy_request(request, dom_request);
        const auto dom_response = handle_request(dom_request);
        const auto* website = find_website(dom_request);
        const bool compression_enabled = website
            ? website->static_files.enable_compression
            : config_.static_files.enable_compression;
        copy_response(dom_request, dom_response, response, compression_enabled);
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - started);
        spdlog::info("{} {} {} {}us", dom_request.method, dom_request.path,
                     dom_response.status, elapsed.count());
    };

    spdlog::info("Starting {} server on {}:{}",
                 config_.tls.enabled ? "HTTPS" : "HTTP",
                 config_.server.address, config_.server.port);
    if (!config_.tls.enabled) {
        return detail::run_http(config_.server, impl_->state, impl_->port, handler);
    }

    httplib::SSLServer server(config_.tls.cert_file.c_str(), config_.tls.key_file.c_str());
    const auto timeout = std::max(1, config_.server.connection_timeout);
    server.set_payload_max_length(config_.server.max_request_size);
    server.set_read_timeout(timeout, 0);
    server.set_write_timeout(timeout, 0);
    server.set_idle_interval(0, 50'000);
    server.new_task_queue = [this, &server] {
        const auto threads = std::clamp<size_t>(config_.server.threads, 1, 64);
        auto queue = std::make_unique<TlsTaskQueue>(threads, server, impl_->state);
        auto expected = ServerState::starting;
        impl_->state.compare_exchange_strong(expected, ServerState::ready);
        queue->on_idle();
        return queue.release();
    };
    server.Get(".*", handler);
    server.Post(".*", handler);
    server.Put(".*", handler);
    server.Patch(".*", handler);
    server.Delete(".*", handler);
    server.Options(".*", handler);
    const auto port = config_.server.port;
    if (port == 0) {
        const int chosen = server.bind_to_any_port(config_.server.address);
        if (chosen < 0) return false;
        impl_->port.store(static_cast<uint16_t>(chosen));
    } else {
        if (!server.bind_to_port(config_.server.address, port)) return false;
        impl_->port.store(port);
    }
    return server.listen_after_bind();
}

void DomHTTP::stop() noexcept {
    using detail::ServerState;
    auto state = impl_->state.load();
    while (state == ServerState::starting || state == ServerState::ready) {
        if (impl_->state.compare_exchange_weak(state, ServerState::stopping)) return;
    }
}

bool DomHTTP::is_running() const noexcept {
    return impl_->state.load() == detail::ServerState::ready;
}

uint16_t DomHTTP::bound_port() const noexcept {
    return is_running() ? impl_->port.load() : 0;
}

void DomHTTP::listen() {
    if (!serve()) spdlog::error("DomHTTP listen failed on {}:{}", config_.server.address,
                                 config_.server.port);
}

void DomHTTP::listen(std::string_view address, uint16_t port) {
    config_.server.address = address;
    config_.server.port = port;
    listen();
}

} // namespace domhttp
