// mime.h — MIME type detection utilities
#ifndef DOMHTTP_MIME_H
#define DOMHTTP_MIME_H

#include <string>
#include <string_view>

namespace domhttp {

class MimeDetector {
public:
    static std::string detect(std::string_view path);
    static std::string detect_content(std::string_view path, std::string_view content);
    static std::string detect_by_extension(std::string_view ext);
    static void add_mapping(std::string_view ext, std::string_view mime_type);
};

} // namespace domhttp

#endif
