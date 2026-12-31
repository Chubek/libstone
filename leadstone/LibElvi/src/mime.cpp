// mime.cpp — MIME type detection
#include "domhttp/mime.h"
#include <unordered_map>
#include <algorithm>

namespace domhttp {

static std::unordered_map<std::string, std::string>& mime_map() {
    static std::unordered_map<std::string, std::string> map = {
        {"html", "text/html; charset=utf-8"},
        {"htm",  "text/html; charset=utf-8"},
        {"css",  "text/css; charset=utf-8"},
        {"js",   "application/javascript; charset=utf-8"},
        {"json", "application/json"},
        {"xml",  "application/xml"},
        {"png",  "image/png"},
        {"jpg",  "image/jpeg"},
        {"jpeg", "image/jpeg"},
        {"gif",  "image/gif"},
        {"svg",  "image/svg+xml"},
        {"ico",  "image/x-icon"},
        {"webp", "image/webp"},
        {"txt",  "text/plain; charset=utf-8"},
        {"csv",  "text/csv; charset=utf-8"},
        {"pdf",  "application/pdf"},
        {"zip",  "application/zip"},
        {"gz",   "application/gzip"},
        {"tar",  "application/x-tar"},
        {"mp3",  "audio/mpeg"},
        {"mp4",  "video/mp4"},
        {"ogg",  "audio/ogg"},
        {"wav",  "audio/wav"},
        {"woff", "font/woff"},
        {"woff2","font/woff2"},
        {"ttf",  "font/ttf"},
        {"otf",  "font/otf"},
        {"wasm", "application/wasm"},
    };
    return map;
}

std::string MimeDetector::detect(std::string_view path) {
    auto pos = path.rfind('.');
    if (pos == std::string_view::npos) return "application/octet-stream";
    return detect_by_extension(path.substr(pos + 1));
}

std::string MimeDetector::detect_content(std::string_view path, std::string_view content) {
    if (content.size() >= 8 && content.substr(0, 8) == "\x89PNG\r\n\x1a\n") {
        return "image/png";
    }
    if (content.size() >= 3 && content.substr(0, 3) == "\xff\xd8\xff") {
        return "image/jpeg";
    }
    if (content.size() >= 6 &&
        (content.substr(0, 6) == "GIF87a" || content.substr(0, 6) == "GIF89a")) {
        return "image/gif";
    }
    if (content.size() >= 4 && content.substr(0, 4) == "%PDF") {
        return "application/pdf";
    }
    if (content.size() >= 4 && content.substr(0, 4) == "PK\x03\x04") {
        return "application/zip";
    }
    return detect(path);
}

std::string MimeDetector::detect_by_extension(std::string_view ext) {
    std::string lower(ext);
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
    auto& map = mime_map();
    auto it = map.find(lower);
    if (it != map.end()) return it->second;
    return "application/octet-stream";
}

void MimeDetector::add_mapping(std::string_view ext, std::string_view mime_type) {
    std::string key(ext);
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (!key.empty() && key.front() == '.') key.erase(key.begin());
    mime_map()[std::move(key)] = std::string(mime_type);
}

} // namespace domhttp
