#pragma once

#include <postscript/output.hpp>
#include <mulib-color-adaptation.h>
#include <mulib-color-transfer.h>
#include <mulib-paint-sample.h>
#include <mulib-raster.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace quoinstone::postscript::raster {

using Object = RecordedValue::Object;
using Array = RecordedValue::Array;
using Transform = std::array<double, 6>;
using Box = std::array<double, 4>;
using Components = std::array<double, 4>;

inline const RecordedValue* field(const Object& object, std::string_view key) {
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &it->second;
}

template<typename T>
const T& as(const RecordedValue* value) {
    if (value) {
        if (const auto* result = std::get_if<T>(&value->value)) return *result;
    }
    throw std::invalid_argument("missing or invalid raster paint metadata");
}

inline double number(const RecordedValue* value) {
    if (value) {
        if (const auto* n = std::get_if<std::int64_t>(&value->value)) return static_cast<double>(*n);
        if (const auto* n = std::get_if<double>(&value->value); n && std::isfinite(*n)) return *n;
    }
    throw std::invalid_argument("invalid raster paint number");
}

template<std::size_t N>
std::array<double, N> numbers(const RecordedValue* value) {
    const auto& a = as<Array>(value);
    if (a.size() != N) throw std::invalid_argument("invalid raster paint array length");
    std::array<double, N> result{};
    for (std::size_t i = 0; i < N; ++i) result[i] = number(&a[i]);
    return result;
}

inline mulib_xy map(const Transform& m, double x, double y) {
    return {m[0]*x + m[2]*y + m[4], m[1]*x + m[3]*y + m[5]};
}

inline Transform inverse(const Transform& m) {
    const double det = m[0]*m[3]-m[1]*m[2];
    if (!std::isfinite(det) || det == 0) throw std::invalid_argument("singular raster paint matrix");
    const Transform result{m[3]/det, -m[1]/det, -m[2]/det, m[0]/det,
        (m[2]*m[5]-m[3]*m[4])/det, (m[1]*m[4]-m[0]*m[5])/det};
    for (double v : result)
        if (!std::isfinite(v)) throw std::invalid_argument("invalid inverse raster paint matrix");
    return result;
}

inline bool contains(const Box& box, mulib_xy p) {
    return p.x >= box[0] && p.x < box[2] && p.y >= box[1] && p.y < box[3];
}

inline unsigned byte_component(double n) {
    if (!std::isfinite(n)) throw std::invalid_argument("nonfinite raster color component");
    return static_cast<unsigned>(std::lround(255*std::clamp(n, 0.0, 1.0)));
}

inline uint32_t rgb(double r, double g, double b) {
    return mulib_rgba8(byte_component(r), byte_component(g), byte_component(b), 255);
}

enum class DeviceSpace { gray = 1, rgb = 3, cmyk = 4 };

inline DeviceSpace device_space(std::string_view name) {
    if (name == "DeviceGray") return DeviceSpace::gray;
    if (name == "DeviceRGB") return DeviceSpace::rgb;
    if (name == "DeviceCMYK") return DeviceSpace::cmyk;
    throw std::invalid_argument("unsupported raster color space: " + std::string(name));
}

inline uint32_t color(DeviceSpace space, Components c) {
    for (unsigned i = 0; i < static_cast<unsigned>(space); ++i) {
        if (!std::isfinite(c[i])) throw std::invalid_argument("nonfinite raster color component");
        c[i] = std::clamp(c[i], 0.0, 1.0);
    }
    if (space == DeviceSpace::gray) return rgb(c[0], c[0], c[0]);
    if (space == DeviceSpace::rgb) return rgb(c[0], c[1], c[2]);
    // Same subtractive device conversion as PostScript currentrgbcolor.
    return rgb(1-c[0]-c[3], 1-c[1]-c[3], 1-c[2]-c[3]);
}

inline uint32_t xyz_color(const Transform& xyz_white) {
    const auto* white = xyz_white.data()+3;
    const double d65[] = {0.950455927, 1, 1.089057751};
    mulib_color_mat3 adapt{}, xyz_to_rgb{};
    if (!mulib_color_adaptation_bradford(white, d65, &adapt) ||
        !mulib_color_primaries_inverse(mulib_color_primaries_rec709_xyz(), &xyz_to_rgb))
        throw std::invalid_argument("invalid CIE source white point");
    double linear[3];
    mulib_color_primaries_apply(mulib_color_primaries_mul(xyz_to_rgb, adapt), xyz_white.data(), linear);
    for (auto& c : linear) c = mulib_color_transfer_encode(MULIB_COLOR_TF_SRGB, c);
    return rgb(linear[0], linear[1], linear[2]);
}

inline uint32_t solid_color(const RecordedMark& mark) {
    std::string_view family = mark.color_space;
    Components values{};
    if (const auto* resolved = field(mark.details, "raster_color")) {
        const auto& data = as<Object>(resolved);
        family = as<std::string>(field(data, "space"));
        const auto* c = field(data, "components");
        if (family == "None") return 0;
        if (family == "CIE-XYZ") return xyz_color(numbers<6>(c));
        const auto space = device_space(family);
        const auto& array = as<Array>(c);
        if (array.size() != static_cast<unsigned>(space))
            throw std::invalid_argument("invalid resolved raster color");
        for (std::size_t i = 0; i < array.size(); ++i) values[i] = number(&array[i]);
        return color(space, values);
    }
    const auto space = device_space(family);
    if (mark.color.size() != static_cast<unsigned>(space))
        throw std::invalid_argument("invalid device color length");
    for (std::size_t i = 0; i < mark.color.size(); ++i) {
        if (!(mark.color[i] >= 0 && mark.color[i] <= 1))
            throw std::invalid_argument("invalid device color component");
        values[i] = mark.color[i];
    }
    return color(space, values);
}

inline std::vector<double> sequence(const Object& data, std::string_view key,
                                    std::size_t count, std::vector<double> fallback = {}) {
    const auto* entry = field(data, key);
    if (!entry && !fallback.empty()) return fallback;
    const auto& array = as<Array>(entry);
    if (array.size() != count) throw std::invalid_argument("invalid shading array length");
    std::vector<double> result;
    result.reserve(count);
    for (const auto& item : array) result.push_back(number(&item));
    return result;
}

inline void ordered_pairs(const std::vector<double>& pairs) {
    for (std::size_t i = 0; i < pairs.size(); i += 2)
        if (pairs[i] > pairs[i+1]) throw std::invalid_argument("reversed shading range");
}

inline double interpolate(double from, double to, double t) {
    return (1-t)*from+t*to;
}

class ShadingFunction {
public:
    ShadingFunction(const RecordedValue* value, unsigned inputs, unsigned channels,
                    unsigned depth = 0) : inputs_(inputs), channels_(channels) {
        if (depth >= 16) throw std::length_error("shading function nesting exceeds limit");
        if (value && std::holds_alternative<Array>(value->value)) {
            const auto& functions = as<Array>(value);
            if (functions.size() != channels) throw std::invalid_argument("invalid shading function array");
            for (const auto& function : functions)
                children_.emplace_back(&function, inputs, 1, depth+1);
            return;
        }
        const auto& data = as<Object>(value);
        const double type = number(field(data, "FunctionType"));
        domain_ = sequence(data, "Domain", 2*inputs);
        ordered_pairs(domain_);
        if (field(data, "Range")) {
            range_ = sequence(data, "Range", 2*channels);
            ordered_pairs(range_);
        }
        if (type == 0) {
            type_ = 0;
            prepare_samples(data);
        } else if (type == 2 && inputs == 1) {
            type_ = 2;
            c0_ = sequence(data, "C0", channels, channels == 1 ? std::vector<double>{0} : std::vector<double>{});
            c1_ = sequence(data, "C1", channels, channels == 1 ? std::vector<double>{1} : std::vector<double>{});
            exponent_ = number(field(data, "N"));
            if ((domain_[0] < 0 && std::floor(exponent_) != exponent_) ||
                (exponent_ < 0 && domain_[0] <= 0 && domain_[1] >= 0))
                throw std::invalid_argument("invalid shading function exponent");
        } else if (type == 3 && inputs == 1) {
            type_ = 3;
            const auto& functions = as<Array>(field(data, "Functions"));
            if (functions.empty()) throw std::invalid_argument("empty shading stitching function");
            bounds_ = sequence(data, "Bounds", functions.size()-1);
            bounds_.insert(bounds_.begin(), domain_[0]);
            bounds_.push_back(domain_[1]);
            for (std::size_t i = 1; i < bounds_.size(); ++i)
                if (bounds_[i] <= bounds_[i-1]) throw std::invalid_argument("invalid stitching bounds");
            encode_ = sequence(data, "Encode", 2*functions.size());
            for (const auto& function : functions)
                children_.emplace_back(&function, inputs, channels, depth+1);
        } else {
            throw std::invalid_argument("unsupported raster shading function type");
        }
    }

    Components sample(std::array<double, 2> input) const {
        Components output{};
        if (type_ == -1) {
            for (unsigned i = 0; i < channels_; ++i) output[i] = children_[i].sample(input)[0];
            return output;
        }
        for (unsigned i = 0; i < inputs_; ++i)
            input[i] = std::clamp(input[i], domain_[2*i], domain_[2*i+1]);
        if (type_ == 0) {
            output = sampled(input);
        } else if (type_ == 2) {
            const double t = std::pow(input[0], exponent_);
            for (unsigned i = 0; i < channels_; ++i)
                output[i] = c0_[i]+t*(c1_[i]-c0_[i]);
        } else {
            auto next = std::upper_bound(bounds_.begin(), bounds_.end()-1, input[0]);
            const auto i = static_cast<std::size_t>(next-bounds_.begin()-1);
            const double t = (input[0]-bounds_[i])/(bounds_[i+1]-bounds_[i]);
            output = children_[i].sample({interpolate(encode_[2*i], encode_[2*i+1], t), 0});
        }
        for (unsigned i = 0; i < channels_; ++i) {
            if (std::isnan(output[i])) throw std::invalid_argument("invalid shading function result");
            if (!range_.empty()) output[i] = std::clamp(output[i], range_[2*i], range_[2*i+1]);
        }
        return output;
    }

private:
    void prepare_samples(const Object& data) {
        if (range_.empty()) throw std::invalid_argument("missing sampled shading range");
        if (const auto* order = field(data, "Order"); order && number(order) != 1)
            throw std::invalid_argument("unsupported sampled shading interpolation order");
        const auto& bytes = as<std::string>(field(data, "DataSource"));
        const auto bits = number(field(data, "BitsPerSample"));
        if (bits != 1 && bits != 2 && bits != 4 && bits != 8 && bits != 12 &&
            bits != 16 && bits != 24 && bits != 32)
            throw std::invalid_argument("invalid shading sample bit width");
        const auto sizes = sequence(data, "Size", inputs_);
        std::size_t count = channels_;
        std::vector<double> defaults;
        for (unsigned i = 0; i < inputs_; ++i) {
            if (sizes[i] < 1 || sizes[i] > (bytes.size()*8/bits)/count || std::floor(sizes[i]) != sizes[i])
                throw std::invalid_argument("invalid or truncated shading sample table");
            size_[i] = static_cast<std::size_t>(sizes[i]);
            count *= size_[i];
            defaults.insert(defaults.end(), {0, sizes[i]-1});
        }
        encode_ = sequence(data, "Encode", 2*inputs_, defaults);
        decode_ = sequence(data, "Decode", 2*channels_, range_);
        bits_ = static_cast<unsigned>(bits);
        bytes_ = bytes;
    }

    Components sampled(const std::array<double, 2>& input) const {
        std::array<std::size_t, 2> low{}, high{};
        std::array<double, 2> fraction{};
        for (unsigned i = 0; i < inputs_; ++i) {
            const double span = domain_[2*i+1]-domain_[2*i];
            const double t = span ? (input[i]-domain_[2*i])/span : 0;
            const double pos = std::clamp(interpolate(encode_[2*i], encode_[2*i+1], t),
                                          0.0, static_cast<double>(size_[i]-1));
            if (!std::isfinite(pos)) throw std::invalid_argument("invalid shading sample coordinate");
            low[i] = static_cast<std::size_t>(pos);
            high[i] = std::min(low[i]+1, size_[i]-1);
            fraction[i] = pos-low[i];
        }
        Components output{};
        for (unsigned corner = 0; corner < (1u << inputs_); ++corner) {
            const auto x = (corner & 1) ? high[0] : low[0];
            const auto y = (corner & 2) ? high[1] : low[1];
            const double wx = (corner & 1) ? fraction[0] : 1-fraction[0];
            const double wy = (corner & 2) ? fraction[1] : 1-fraction[1];
            std::size_t bit = (y*size_[0]+x)*channels_*bits_;
            for (unsigned c = 0; c < channels_; ++c) {
                std::uint32_t raw = 0;
                for (unsigned k = 0; k < bits_; ++k, ++bit)
                    raw = (raw << 1) | ((static_cast<unsigned char>(bytes_[bit/8]) >> (7-bit%8)) & 1u);
                output[c] += wx*wy*interpolate(decode_[2*c], decode_[2*c+1],
                                              raw/(std::ldexp(1.0, bits_)-1));
            }
        }
        return output;
    }

    int type_ = -1;
    unsigned inputs_, channels_, bits_ = 0;
    double exponent_ = 1;
    std::vector<double> domain_, range_, c0_, c1_, bounds_, encode_, decode_;
    std::vector<ShadingFunction> children_;
    std::array<std::size_t, 2> size_{};
    std::string_view bytes_;
};

inline DeviceSpace shading_space(const Object& shading) {
    const auto* space = field(shading, "colorspace");
    if (space && std::holds_alternative<Array>(space->value)) {
        const auto& array = as<Array>(space);
        if (array.size() == 1) space = &array[0];
    }
    return device_space(as<std::string>(space));
}

class Shading {
public:
    Shading(const Object& data, const Transform& space_to_page, bool pattern)
        : type_(shading_type(data)), space_(shading_space(data)), local_(inverse(space_to_page)),
          function_(field(data, "function"), type_ == 1 ? 2 : 1, static_cast<unsigned>(space_)) {
        if (const auto* box = field(data, "bbox")) bbox_ = numbers<4>(box);
        if (pattern && field(data, "background")) {
            const auto channels = sequence(data, "background", static_cast<unsigned>(space_));
            Components values{};
            std::copy(channels.begin(), channels.end(), values.begin());
            background_ = color(space_, values);
        }
        if (type_ == 1) {
            if (const auto* m = field(data, "matrix")) domain_local_ = inverse(numbers<6>(m));
            if (const auto* domain = field(data, "domain")) domain_ = numbers<4>(domain);
            return;
        }
        const auto values = sequence(data, "coords", type_ == 2 ? 4 : 6);
        std::copy(values.begin(), values.end(), coords_.begin());
        for (double n : values)
            if (std::abs(n) > 1e15) throw std::invalid_argument("shading coordinate exceeds limit");
        if (type_ == 2 && coords_[0] == coords_[2] && coords_[1] == coords_[3])
            throw std::invalid_argument("coincident axial shading endpoints");
        if (type_ == 3 && (coords_[2] < 0 || coords_[5] < 0 ||
            (coords_[0] == coords_[3] && coords_[1] == coords_[4] && coords_[2] == coords_[5])))
            throw std::invalid_argument("invalid radial shading circles");
        if (const auto* domain = field(data, "domain")) {
            const auto pair = numbers<2>(domain);
            domain_[0] = pair[0]; domain_[1] = pair[1];
        }
        if (const auto* entry = field(data, "extend")) {
            const auto& extend = as<Array>(entry);
            if (extend.size() != 2) throw std::invalid_argument("invalid shading extension");
            extend0_ = as<bool>(&extend[0]); extend1_ = as<bool>(&extend[1]);
        }
    }

    uint32_t sample(mulib_xy p) const {
        p = map(local_, p.x, p.y);
        if (!std::isfinite(p.x) || !std::isfinite(p.y))
            throw std::invalid_argument("shading sample coordinate overflow");
        if (bbox_ && !contains(*bbox_, p)) return background_;
        if (type_ == 1) {
            p = map(domain_local_, p.x, p.y);
            if (p.x < domain_[0] || p.x > domain_[1] || p.y < domain_[2] || p.y > domain_[3])
                return background_;
            return color(space_, function_.sample({p.x, p.y}));
        }
        double t;
        const mulib_xy start{coords_[0], coords_[1]};
        const bool covered = type_ == 2
            ? mulib_axial_parameter(p, start, {coords_[2], coords_[3]}, extend0_, extend1_, &t)
            : mulib_radial_parameter(p, start, coords_[2], {coords_[3], coords_[4]}, coords_[5],
                                     extend0_, extend1_, &t);
        if (!covered) return background_;
        return color(space_, function_.sample({interpolate(domain_[0], domain_[1], t), 0}));
    }

private:
    static int shading_type(const Object& data) {
        const double type = number(field(data, "type"));
        if (type != 1 && type != 2 && type != 3)
            throw std::invalid_argument("unsupported raster mesh shading type");
        return static_cast<int>(type);
    }

    int type_;
    DeviceSpace space_;
    Transform local_, domain_local_{1, 0, 0, 1, 0, 0}, coords_{};
    ShadingFunction function_;
    std::optional<Box> bbox_;
    Box domain_{0, 1, 0, 1};
    uint32_t background_ = 0;
    bool extend0_ = false, extend1_ = false;
};

} // namespace quoinstone::postscript::raster
