#include <edir/adapters.hpp>
#include <algorithm>
namespace edir::adapters {
std::size_t ImportResult::codec_count() const noexcept {
    return static_cast<std::size_t>(std::count_if(profile.forms.begin(),profile.forms.end(),
        [](const Form& f){return f.availability==Availability::codec;}));
}
std::size_t ImportResult::external_count() const noexcept {
    return static_cast<std::size_t>(std::count_if(profile.forms.begin(),profile.forms.end(),
        [](const Form& f){return f.availability==Availability::external;}));
}
std::size_t ImportResult::metadata_count() const noexcept {
    return profile.forms.size()-codec_count()-external_count();
}
}
