#ifndef QUOTEX_EXTENSIONS_GVIZ_H
#define QUOTEX_EXTENSIONS_GVIZ_H

#include "extensions.h"
#include <string>
#include <vector>
#include <map>

namespace quotex {

class Engine;

// Graph description using a simple DOT-like format
// that can be parsed by domgviz
class GvizExtension : public Extension {
public:
    enum class Backend { Dot, TikZ, GraphJS, Asymptote, PSTricks };

    struct GraphOptions {
        Backend backend = Backend::Dot;
        bool directed = true;
        std::string name;
        std::map<std::string, std::string> graph_attrs;
        std::map<std::string, std::string> node_defaults;
        std::map<std::string, std::string> edge_defaults;
        
        // Backend-specific options
        // TikZ
        double tikz_radius_cm = 3.0;
        double tikz_parallel_bend_degrees = 18.0;
        bool tikz_standalone = false;
        
        // GraphJS
        unsigned graphjs_width = 960;
        unsigned graphjs_height = 640;
        std::string graphjs_title = "DomGViz";
        
        // Asymptote
        double asymptote_width_cm = 14.0;
        double asymptote_layout_radius = 120.0;
        double asymptote_node_radius = 20.0;
        double asymptote_parallel_spacing = 28.0;
        
        // PSTricks
        double pstricks_width_cm = 14.0;
        double pstricks_height_cm = 10.0;
        double pstricks_layout_radius_cm = 3.2;
        double pstricks_node_radius_cm = 0.42;
        double pstricks_parallel_spacing_cm = 0.28;
        bool pstricks_standalone = true;
        
        static GraphOptions defaults() { return GraphOptions{}; }
    };

    struct Node {
        std::string id;
        std::map<std::string, std::string> attributes;
    };

    struct Edge {
        std::string source;
        std::string target;
        std::map<std::string, std::string> attributes;
    };

    GvizExtension();
    ~GvizExtension();

    const char* name() const override { return "gviz"; }
    const char* version() const override { return "0.1.0"; }

    void initialize(Engine& engine) override;
    void shutdown() override;
    void begin_document() override;
    void end_document() override;

    // Parse a DOT-like graph description
    bool parse_graph(const std::string& dot_source);

    // Build graph programmatically
    void clear_graph();
    void set_directed(bool directed);
    void set_name(const std::string& name);
    void set_graph_attr(const std::string& key, const std::string& value);
    void set_node_default(const std::string& key, const std::string& value);
    void set_edge_default(const std::string& key, const std::string& value);
    void add_node(const std::string& id, const std::map<std::string, std::string>& attrs = {});
    void add_edge(const std::string& source, const std::string& target, 
                  const std::map<std::string, std::string>& attrs = {});

    // Render the graph using the specified backend
    std::string render(const GraphOptions& options = GraphOptions::defaults());
    std::string render_dot();
    std::string render_tikz(const GraphOptions& options = GraphOptions::defaults());
    std::string render_graphjs(const GraphOptions& options = GraphOptions::defaults());
    std::string render_asymptote(const GraphOptions& options = GraphOptions::defaults());
    std::string render_pstricks(const GraphOptions& options = GraphOptions::defaults());

    // Write rendered output to a file
    bool write_to_file(const std::string& path, const GraphOptions& options = GraphOptions::defaults());

    // Get graph statistics
    size_t node_count() const;
    size_t edge_count() const;
    bool is_directed() const;
    const std::string& graph_name() const;
    const std::vector<Node>& nodes() const;
    const std::vector<Edge>& edges() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quotex

#endif // QUOTEX_EXTENSIONS_GVIZ_H
