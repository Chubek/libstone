#ifndef DOMBUILD_BEELD_PARSER_H
#define DOMBUILD_BEELD_PARSER_H

#include "dombuild/types.h"
#include <memory>
#include <string>

namespace dombuild {

class Project;
class Buildlet;

struct BeeldParseResult {
    std::unique_ptr<Project> project;
    StringList errors;
    StringList warnings;
};

class BeeldParser {
public:
    BeeldParser();
    ~BeeldParser();

    BeeldParseResult parse_file(const std::string &file_path);
    BeeldParseResult parse_string(const std::string &source,
                                   const std::string &source_name = "<string>");

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dombuild

#endif // DOMBUILD_BEELD_PARSER_H
