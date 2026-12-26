#pragma once
#include <quoinstone/document.hpp>
// QuoinTeX uses the native Plain TeX profile.
namespace quoinstone::tex {
using Engine=document::Compiler;
using Options=document::Options;
using Result=document::Result;
using Format=document::Format;
inline Engine make_engine(){Engine engine;engine.use_plain_tex();return engine;}
}
