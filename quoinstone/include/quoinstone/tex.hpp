#pragma once
#include <quoinstone/document.hpp>
// Engine SDK: a TeX format is a configuration of the compiler, not a second parser.
namespace quoinstone::tex {
using Engine=document::Compiler;
using Options=document::Options;
using Result=document::Result;
using Format=document::Format;
inline Engine make_engine(){return Engine();}
}
