#include "gviz.h"

#include <domgviz/DGV-Common.hpp>
#include <domgviz/DGV-Dot.hpp>
#include <domgviz/DGV-TikZ.hpp>
#include <domgviz/DGV-GraphJS.hpp>
#include <domgviz/DGV-Asymptote.hpp>
#include <domgviz/DGV-PSTricks.hpp>

#include <fstream>
#include <sstream>
#include <stdexcept>

namespace quotex {

struct GvizExtension::Impl {
    domgviz::Graph graph;
    std::vector<Node> cached_nodes;
    std::vector<Edge> cached_edges;
    bool dirty = true;
};

GvizExtension::GvizExtension() : impl_(std::make_unique<Impl>()) {}

GvizExtension::~GvizExtension() = default;

void GvizExtension::initialize(Engine& engine) {
    (void)engine;
}

void GvizExtension::shutdown() {}

void GvizExtension::begin_document() {}

void GvizExtension::end_document() {}

bool GvizExtension::parse_graph(const std::string& dot_source) {
    try {
        impl_->graph = domgviz::parse_text(dot_source);
        impl_->dirty = true;
        return true;
    } catch (const domgviz::ParseException& e) {
        return false;
    } catch (const std::exception&) {
        return false;
    }
}

void GvizExtension::clear_graph() {
    impl_->graph = domgviz::Graph();
    impl_->cached_nodes.clear();
    impl_->cached_edges.clear();
    impl_->dirty = true;
}

void GvizExtension::set_directed(bool directed) {
    impl_->graph.directed(directed);
    impl_->dirty = true;
}

void GvizExtension::set_name(const std::string& name) {
    impl_->graph.name(name);
    impl_->dirty = true;
}

void GvizExtension::set_graph_attr(const std::string& key, const std::string& value) {
    impl_->graph.attributes({{key, value}});
    impl_->dirty = true;
}

void GvizExtension::set_node_default(const std::string& key, const std::string& value) {
    impl_->graph.node_defaults({{key, value}});
    impl_->dirty = true;
}

void GvizExtension::set_edge_default(const std::string& key, const std::string& value) {
    impl_->graph.edge_defaults({{key, value}});
    impl_->dirty = true;
}

void GvizExtension::add_node(const std::string& id, const std::map<std::string, std::string>& attrs) {
    domgviz::Attributes gviz_attrs;
    for (const auto& [k, v] : attrs) {
        gviz_attrs[k] = v;
    }
    impl_->graph.node(id, std::move(gviz_attrs));
    impl_->dirty = true;
}

void GvizExtension::add_edge(const std::string& source, const std::string& target,
                             const std::map<std::string, std::string>& attrs) {
    domgviz::Attributes gviz_attrs;
    for (const auto& [k, v] : attrs) {
        gviz_attrs[k] = v;
    }
    impl_->graph.edge(source, target, std::move(gviz_attrs));
    impl_->dirty = true;
}

std::string GvizExtension::render(const GraphOptions& options) {
    switch (options.backend) {
        case Backend::Dot:
            return render_dot();
        case Backend::TikZ:
            return render_tikz(options);
        case Backend::GraphJS:
            return render_graphjs(options);
        case Backend::Asymptote:
            return render_asymptote(options);
        case Backend::PSTricks:
            return render_pstricks(options);
    }
    return "";
}

std::string GvizExtension::render_dot() {
    return domgviz::to_dot(impl_->graph);
}

std::string GvizExtension::render_tikz(const GraphOptions& options) {
    domgviz::TikZOptions tikz_opts;
    tikz_opts.standalone = options.tikz_standalone;
    tikz_opts.radius_cm = options.tikz_radius_cm;
    tikz_opts.parallel_bend_degrees = options.tikz_parallel_bend_degrees;
    return domgviz::to_tikz(impl_->graph, tikz_opts);
}

std::string GvizExtension::render_graphjs(const GraphOptions& options) {
    domgviz::GraphJSOptions graphjs_opts;
    graphjs_opts.width = options.graphjs_width;
    graphjs_opts.height = options.graphjs_height;
    graphjs_opts.title = options.graphjs_title;
    return domgviz::to_graphjs(impl_->graph, graphjs_opts);
}

std::string GvizExtension::render_asymptote(const GraphOptions& options) {
    domgviz::AsymptoteOptions asymptote_opts;
    asymptote_opts.width_cm = options.asymptote_width_cm;
    asymptote_opts.layout_radius = options.asymptote_layout_radius;
    asymptote_opts.node_radius = options.asymptote_node_radius;
    asymptote_opts.parallel_spacing = options.asymptote_parallel_spacing;
    return domgviz::to_asymptote(impl_->graph, asymptote_opts);
}

std::string GvizExtension::render_pstricks(const GraphOptions& options) {
    domgviz::PSTricksOptions pstricks_opts;
    pstricks_opts.width_cm = options.pstricks_width_cm;
    pstricks_opts.height_cm = options.pstricks_height_cm;
    pstricks_opts.layout_radius_cm = options.pstricks_layout_radius_cm;
    pstricks_opts.node_radius_cm = options.pstricks_node_radius_cm;
    pstricks_opts.parallel_spacing_cm = options.pstricks_parallel_spacing_cm;
    pstricks_opts.standalone = options.pstricks_standalone;
    return domgviz::to_pstricks(impl_->graph, pstricks_opts);
}

bool GvizExtension::write_to_file(const std::string& path, const GraphOptions& options) {
    std::ofstream out(path);
    if (!out) return false;
    out << render(options);
    return true;
}

size_t GvizExtension::node_count() const {
    return impl_->graph.nodes().size();
}

size_t GvizExtension::edge_count() const {
    return impl_->graph.edges().size();
}

bool GvizExtension::is_directed() const {
    return impl_->graph.is_directed();
}

const std::string& GvizExtension::graph_name() const {
    return impl_->graph.graph_name();
}

const std::vector<GvizExtension::Node>& GvizExtension::nodes() const {
    if (impl_->dirty) {
        impl_->cached_nodes.clear();
        const auto& gviz_nodes = impl_->graph.nodes();
        impl_->cached_nodes.reserve(gviz_nodes.size());
        for (const auto& n : gviz_nodes) {
            Node node;
            node.id = n.id;
            for (const auto& [k, v] : n.attributes) {
                node.attributes[k] = v;
            }
            impl_->cached_nodes.push_back(std::move(node));
        }
        impl_->dirty = false;
    }
    return impl_->cached_nodes;
}

const std::vector<GvizExtension::Edge>& GvizExtension::edges() const {
    if (impl_->dirty) {
        impl_->cached_edges.clear();
        const auto& gviz_edges = impl_->graph.edges();
        impl_->cached_edges.reserve(gviz_edges.size());
        for (const auto& e : gviz_edges) {
            Edge edge;
            edge.source = e.source;
            edge.target = e.target;
            for (const auto& [k, v] : e.attributes) {
                edge.attributes[k] = v;
            }
            impl_->cached_edges.push_back(std::move(edge));
        }
        impl_->dirty = false;
    }
    return impl_->cached_edges;
}

} // namespace quotex
