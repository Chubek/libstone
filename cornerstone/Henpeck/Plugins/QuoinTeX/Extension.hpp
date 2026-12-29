#pragma once
#include "QuoinTeX.hpp"
#include <quoinstone/tex.hpp>

namespace henpeck::plugins::quointex {
inline void install(quoinstone::tex::Engine& engine){
    engine.define_node("henpeckheading","h1",1);
    engine.define_node("henpecktheorem","h2",1);
    engine.define_node("henpeckclaim","mono",1);
    engine.define_node("henpeckstep","mono",1);
    engine.define_node("henpeckproof","blockquote",1);
}
inline quoinstone::tex::Result compile(std::string_view tex,const quoinstone::tex::Options& options={}){
    auto engine=quoinstone::tex::make_engine();
    install(engine);
    return engine.compile(tex,options);
}
} // namespace henpeck::plugins::quointex
