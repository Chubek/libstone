#pragma once
#include <string>
std::string extract_manifest(std::string& source);
struct ProgramManifest {
    std::string json;
    bool daemonizable;
    bool sandbox_requested;
};
ProgramManifest validate_manifest(const std::string& manifest);
