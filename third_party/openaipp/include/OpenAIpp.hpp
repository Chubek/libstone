/// @file OpenAIpp.hpp
/// @brief Umbrella header for every OpenAIpp abstraction layer.
#pragma once

#include <OpenAIpp/Version.hpp>
#include <OpenAIpp/Error.hpp>
#include <OpenAIpp/Environment.hpp>
#include <OpenAIpp/Url.hpp>
#include <OpenAIpp/Json.hpp>
#include <OpenAIpp/Types.hpp>
#include <OpenAIpp/Cancellation.hpp>
#include <OpenAIpp/Config.hpp>

#include <OpenAIpp/Transport.hpp>
#include <OpenAIpp/HttpTransport.hpp>
#include <OpenAIpp/HttpClient.hpp>

#include <OpenAIpp/Low/Low.hpp>
#include <OpenAIpp/High/High.hpp>

#include <OpenAIpp/Sse.hpp>
#include <OpenAIpp/Streaming.hpp>

#ifndef OPENAIPP_HAS_DSL
#if defined(__has_include)
#if __has_include(<MetaTk/DSLtk/DSLtk.hpp>)
#define OPENAIPP_HAS_DSL 1
#else
#define OPENAIPP_HAS_DSL 0
#endif
#else
#define OPENAIPP_HAS_DSL 0
#endif
#endif

#if OPENAIPP_HAS_DSL
#include <OpenAIpp/DSL/DSL.hpp>
#endif
