#ifndef DOMBUILD_INIT_H
#define DOMBUILD_INIT_H

#include <string>
#include <vector>

namespace dombuild {

struct InitOptions {
    std::string name;
    std::string language;
    std::string backend;
    std::string output_dir;
    bool force = false;
};

class ProjectInitializer {
public:
    explicit ProjectInitializer(const InitOptions &opts);
    ~ProjectInitializer();

    bool initialize();

private:
    InitOptions opts_;

    bool create_dom_build_file();
    bool create_source_stub();
    bool create_directory_structure();
    bool create_config_files();
    bool create_profiles();
};

} // namespace dombuild

#endif // DOMBUILD_INIT_H
