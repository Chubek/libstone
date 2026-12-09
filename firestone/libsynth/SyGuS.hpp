#ifndef FIRESTONE_LIBSYNTH_SYGUS_HPP
#define FIRESTONE_LIBSYNTH_SYGUS_HPP

// Optional SyGuS-IF wire helpers. This is a solver request/response boundary,
// not LibSynth's object language and not a source-code emitter. Every field
// and every decoder/validator comes from the caller.

#include "common.hpp"

#include <cctype>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace libstone::firestone::synth::sygus_wire
{

struct Request
{
  std::string format_version;
  std::string logic;
  std::string feature_set;
  std::string declarations;
  std::string grammar;
  std::string constraints;
  std::string assumptions;
  std::string options;
};

inline std::string
render (const Request &request)
{
  if (request.format_version.empty () || request.logic.empty ()
      || request.feature_set.empty () || request.grammar.empty ()
      || request.constraints.empty ())
    throw std::invalid_argument (
        "SyGuS request needs explicit version, logic, feature set, grammar "
        "and constraints");
  std::string out;
  out += ";; format-version: " + request.format_version + '\n';
  if (!request.options.empty ())
    out += request.options + '\n';
  out += "(set-logic " + request.logic + ")\n";
  out += ";; features: " + request.feature_set + '\n';
  if (!request.declarations.empty ())
    out += request.declarations + '\n';
  out += request.grammar + '\n';
  if (!request.assumptions.empty ())
    out += request.assumptions + '\n';
  out += request.constraints + '\n';
  out += "(check-synth)\n";
  return out;
}

struct Reply
{
  SynthesisReply status;
  std::vector<std::string> definitions;
  std::string regular;
  std::string diagnostic;
  Provenance provenance;
};

namespace detail
{
inline bool
space (char c) noexcept
{
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'
         || c == '\v';
}
inline void
skip (std::string_view text, std::size_t &i) noexcept
{
  while (i < text.size ())
    {
      if (space (text[i]))
        {
          ++i;
          continue;
        }
      if (text[i] == ';')
        {
          while (i < text.size () && text[i] != '\n' && text[i] != '\r')
            ++i;
          continue;
        }
      break;
    }
}
inline bool
balanced (std::string_view text, std::size_t &i, std::string &out)
{
  skip (text, i);
  if (i >= text.size () || text[i] != '(')
    return false;
  const std::size_t start = i;
  std::size_t depth = 0;
  while (i < text.size ())
    {
      const char c = text[i];
      if (c == ';')
        {
          while (i < text.size () && text[i] != '\n' && text[i] != '\r')
            ++i;
          continue;
        }
      if (c == '"')
        {
          ++i;
          while (i < text.size ())
            {
              if (text[i] == '"')
                {
                  if (i + 1 < text.size () && text[i + 1] == '"')
                    {
                      i += 2;
                      continue;
                    }
                  ++i;
                  break;
                }
              ++i;
            }
          continue;
        }
      if (c == '|')
        {
          ++i;
          while (i < text.size () && text[i] != '|')
            ++i;
          if (i < text.size ())
            ++i;
          continue;
        }
      if (c == '(')
        {
          ++depth;
          ++i;
          continue;
        }
      if (c == ')')
        {
          --depth;
          ++i;
          if (depth == 0)
            {
              out.assign (text.substr (start, i - start));
              return true;
            }
          continue;
        }
      ++i;
    }
  return false;
}
inline std::string_view
atom (std::string_view text, std::size_t &i) noexcept
{
  skip (text, i);
  const std::size_t start = i;
  while (i < text.size () && !space (text[i]) && text[i] != '('
         && text[i] != ')' && text[i] != ';')
    ++i;
  return text.substr (start, i - start);
}
} // namespace detail

inline Reply
classify (std::string_view regular, std::string_view diagnostic,
          Provenance provenance)
{
  Reply reply{ SynthesisReply::ParseError,
               {},
               std::string (regular),
               std::string (diagnostic),
               std::move (provenance) };
  std::size_t i = 0;
  detail::skip (regular, i);
  if (i >= regular.size ())
    {
      reply.status = SynthesisReply::TransportFailure;
      reply.diagnostic = "empty regular response";
      return reply;
    }
  const auto first = detail::atom (regular, i);
  if (first == "infeasible")
    {
      reply.status = SynthesisReply::ClaimedInfeasible;
      return reply;
    }
  if (first == "fail")
    {
      reply.status = SynthesisReply::Fail;
      return reply;
    }
  if (first == "unknown")
    {
      reply.status = SynthesisReply::Unknown;
      return reply;
    }
  if (first == "unsupported")
    {
      reply.status = SynthesisReply::Unsupported;
      return reply;
    }
  if (regular.find ("(error", i) != std::string_view::npos)
    {
      reply.status = SynthesisReply::ParseError;
      reply.diagnostic = "solver error response";
      return reply;
    }

  std::size_t cursor = 0;
  while (cursor < regular.size ())
    {
      const auto define = regular.find ("(define-fun", cursor);
      if (define == std::string_view::npos)
        break;
      cursor = define;
      std::string definition;
      if (!detail::balanced (regular, cursor, definition))
        {
          reply.status = SynthesisReply::ParseError;
          reply.diagnostic = "malformed definition form";
          return reply;
        }
      reply.definitions.push_back (std::move (definition));
    }
  if (reply.definitions.empty ())
    {
      reply.status = SynthesisReply::ParseError;
      reply.diagnostic = "no definition forms in regular response";
      return reply;
    }
  reply.status = SynthesisReply::Solution;
  return reply;
}

template <class Candidate, class Decode, class Validate>
Outcome<Candidate>
accept (std::string_view reply_text, Decode decode, Validate validate,
        Budget budget, Provenance provenance)
{
  auto meter = make_meter (budget);
  const Reply reply = classify (reply_text, {}, std::move (provenance));
  if (reply.status != SynthesisReply::Solution)
    {
      switch (reply.status)
        {
        case SynthesisReply::ClaimedInfeasible:
        case SynthesisReply::Fail:
        case SynthesisReply::Unknown:
          meter.mark (SearchStatus::Unknown);
          break;
        case SynthesisReply::Unsupported:
          meter.mark (SearchStatus::Unsupported);
          break;
        case SynthesisReply::ParseError:
        case SynthesisReply::TransportFailure:
          meter.mark (SearchStatus::Error);
          break;
        case SynthesisReply::Solution:
          break;
        }
      return make_empty_outcome<Candidate> (meter, Evidence::None,
                                            reply.diagnostic);
    }
  bool undecided = false;
  bool unsupported = false;
  for (const auto &definition : reply.definitions)
    {
      if (!meter.consume (Tick::Step, 1))
        break;
      if (!meter.consume (Tick::Work, 1))
        break;
      auto candidate = decode (definition);
      if (!candidate)
        continue;
      if (!meter.consume (Tick::Candidate, 1))
        break;
      const auto verdict = validate (*candidate);
      if (verdict == Verification::Accepted)
        {
          meter.mark_found ();
          return make_outcome (
              meter, std::optional<Candidate>{ std::move (*candidate) },
              Evidence::Bounded, "caller decoded and validated solution");
        }
      switch (verdict)
        {
        case Verification::Accepted:
          break;
        case Verification::Refuted:
          break;
        case Verification::Undecided:
          undecided = true;
          break;
        case Verification::Unsupported:
          unsupported = true;
          break;
        case Verification::Limit:
          meter.mark (SearchStatus::Limit);
          break;
        case Verification::Error:
          meter.mark (SearchStatus::Error);
          break;
        case Verification::Cancelled:
          meter.mark (SearchStatus::Cancelled);
          break;
        }
      if (meter.status () != SearchStatus::Exhausted)
        break;
    }
  if (meter.status () == SearchStatus::Exhausted)
    {
      if (unsupported)
        meter.mark (SearchStatus::Unsupported);
      else if (undecided)
        meter.mark (SearchStatus::Unknown);
    }
  return make_empty_outcome<Candidate> (meter, Evidence::None,
                                        meter.status ()
                                                == SearchStatus::Exhausted
                                            ? "no validated solution"
                                            : "solution acceptance stopped");
}

} // namespace libstone::firestone::synth::sygus_wire
#endif // FIRESTONE_LIBSYNTH_SYGUS_HPP
