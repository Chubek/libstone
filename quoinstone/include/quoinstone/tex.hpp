#pragma once
#include <quoinstone/document.hpp>
// QuoinTeX uses extended Plain TeX for paged output.
namespace quoinstone::tex {
using Engine=document::Compiler;
using Options=document::Options;
using Result=document::Result;
using Format=document::Format;
inline Engine make_engine(){Engine engine;engine.use_etex();return engine;}
}
