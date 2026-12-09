#ifndef FIRESTONE_LIBSYNTH_SMTLIB2_SOLVER_HPP
#define FIRESTONE_LIBSYNTH_SMTLIB2_SOLVER_HPP

#include "common.hpp"

#include <cstddef>
#include <exception>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <smtlib2/diagnostic.hpp>
#include <smtlib2/lexer.hpp>
#include <smtlib2/session.hpp>
#include <smtlib2/solver.hpp>

namespace libstone::firestone::synth::smt_session
{

struct Limits;

// Optional, explicitly constructed in-process Headstone SMTLIB2 transport.
// The caller supplies a self-contained SMT-LIB script, requested model names,
// provenance and all limits. This class has no default constructor, no default
// logic, no wall-clock deadline, no process creation, no file-output channel
// and no fixed object language. It returns raw wire text; decoding, replay and
// proof checking remain the caller's responsibility.
namespace detail
{
enum class FormKind
{
  atom,
  list,
  string,
  quoted
};
struct Form
{
  FormKind kind = FormKind::atom;
  std::string_view text;
};

inline constexpr bool
is_space (char c) noexcept
{
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'
         || c == '\v';
}
inline constexpr bool
is_control (char c) noexcept
{
  const auto byte = static_cast<unsigned char> (c);
  return byte < 0x20 || byte == 0x7f;
}
inline void
skip_space (std::string_view text, std::size_t &i) noexcept
{
  while (i < text.size ())
    {
      if (is_space (text[i]))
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
inline std::string_view
trim (std::string_view text) noexcept
{
  std::size_t first = 0, last = text.size ();
  while (first < last && is_space (text[first]))
    ++first;
  while (last > first && is_space (text[last - 1]))
    --last;
  return text.substr (first, last - first);
}
inline bool
scan_string (std::string_view text, std::size_t &i) noexcept
{
  std::size_t j = i;
  if (j >= text.size () || text[j] != '"')
    return false;
  ++j;
  while (j < text.size ())
    {
      if (text[j] == '"')
        {
          if (j + 1 < text.size () && text[j + 1] == '"')
            {
              j += 2;
              continue;
            }
          ++j;
          i = j;
          return true;
        }
      if (is_control (text[j]))
        return false;
      ++j;
    }
  return false;
}
inline bool
scan_quoted (std::string_view text, std::size_t &i) noexcept
{
  std::size_t j = i;
  if (j >= text.size () || text[j] != '|')
    return false;
  ++j;
  while (j < text.size ())
    {
      if (text[j] == '|')
        {
          ++j;
          i = j;
          return true;
        }
      if (text[j] == '\\' || is_control (text[j]))
        return false;
      ++j;
    }
  return false;
}
inline bool
scan_list (std::string_view text, std::size_t &i) noexcept
{
  std::size_t j = i;
  std::size_t depth = 0;
  while (j < text.size ())
    {
      const char c = text[j];
      if (c == ';')
        {
          while (j < text.size () && text[j] != '\n' && text[j] != '\r')
            ++j;
          continue;
        }
      if (is_space (c))
        {
          ++j;
          continue;
        }
      if (c == '"')
        {
          std::size_t next = j;
          if (!scan_string (text, next))
            return false;
          j = next;
          continue;
        }
      if (c == '|')
        {
          std::size_t next = j;
          if (!scan_quoted (text, next))
            return false;
          j = next;
          continue;
        }
      if (c == '(')
        {
          ++depth;
          ++j;
          continue;
        }
      if (c == ')')
        {
          if (depth == 0)
            return false;
          --depth;
          ++j;
          if (depth == 0)
            {
              i = j;
              return true;
            }
          continue;
        }
      ++j;
    }
  return false;
}
inline bool
scan_form (std::string_view text, std::size_t &i, Form &out) noexcept
{
  skip_space (text, i);
  if (i >= text.size ())
    return false;
  const std::size_t start = i;
  const char c = text[i];
  if (c == ')')
    return false;
  if (c == '"')
    {
      std::size_t j = i;
      if (!scan_string (text, j))
        return false;
      out = Form{ FormKind::string, text.substr (start, j - start) };
      i = j;
      return true;
    }
  if (c == '|')
    {
      std::size_t j = i;
      if (!scan_quoted (text, j))
        return false;
      out = Form{ FormKind::quoted, text.substr (start, j - start) };
      i = j;
      return true;
    }
  if (c == '(')
    {
      std::size_t j = i;
      if (!scan_list (text, j))
        return false;
      out = Form{ FormKind::list, text.substr (start, j - start) };
      i = j;
      return true;
    }
  std::size_t j = i;
  while (j < text.size () && !is_space (text[j]) && text[j] != '('
         && text[j] != ')' && text[j] != '"' && text[j] != '|'
         && text[j] != ';')
    ++j;
  if (j == start)
    return false;
  out = Form{ FormKind::atom, text.substr (start, j - start) };
  i = j;
  return true;
}
inline bool
first_word (std::string_view list, std::string_view &word) noexcept
{
  if (list.size () < 2 || list.front () != '(' || list.back () != ')')
    return false;
  std::size_t i = 1;
  skip_space (list, i);
  if (i >= list.size () - 1)
    return false;
  Form form;
  if (!scan_form (list, i, form))
    return false;
  word = form.text;
  return !word.empty ();
}
inline bool
neutral_atom (std::string_view atom) noexcept
{
  return atom == "sat" || atom == "unsat" || atom == "unknown"
         || atom == "unsupported" || atom == "success" || atom == "true"
         || atom == "false";
}
inline bool
parse_pair (std::string_view form, SmtBinding &out)
{
  if (form.size () < 2 || form.front () != '(' || form.back () != ')')
    return false;
  const std::string_view inner = form.substr (1, form.size () - 2);
  std::size_t i = 0;
  skip_space (inner, i);
  if (i >= inner.size ())
    return false;
  std::string_view name;
  if (inner[i] == '|')
    {
      std::size_t j = i;
      if (!scan_quoted (inner, j))
        return false;
      name = inner.substr (i + 1, j - i - 2);
      i = j;
    }
  else
    {
      if (inner[i] == '(' || inner[i] == ')' || inner[i] == '"'
          || inner[i] == ':')
        return false;
      const std::size_t start = i;
      while (i < inner.size () && !is_space (inner[i]) && inner[i] != '('
             && inner[i] != ')' && inner[i] != '"' && inner[i] != '|'
             && inner[i] != ';')
        ++i;
      if (i == start)
        return false;
      name = inner.substr (start, i - start);
    }
  if (name.empty () || name == "error")
    return false;
  Form value;
  if (!scan_form (inner, i, value))
    return false;
  std::size_t after = i;
  skip_space (inner, after);
  if (after != inner.size ())
    return false;
  const std::string_view raw = trim (value.text);
  if (raw.empty ())
    return false;
  out = SmtBinding{ std::string (name.data (), name.size ()),
                    std::string (raw.data (), raw.size ()) };
  return true;
}

// Parse get-value wire text into raw name/value spellings. This is a lexical
// adapter: no Boolean, integer or bit-vector value is decoded or fabricated.
inline std::vector<SmtBinding>
parse_values (std::string_view text)
{
  std::vector<SmtBinding> bindings;
  std::size_t i = 0;
  while (true)
    {
      Form form;
      if (!scan_form (text, i, form))
        {
          std::size_t end = i;
          skip_space (text, end);
          if (end != text.size ())
            return {};
          break;
        }
      if (form.kind == FormKind::atom && neutral_atom (form.text))
        continue;
      if (form.kind != FormKind::list)
        return {};
      std::string_view word;
      if (!first_word (form.text, word) || word == "error"
          || word.front () == ':')
        return {};
      SmtBinding direct;
      if (parse_pair (form.text, direct))
        {
          bindings.push_back (std::move (direct));
          continue;
        }
      const std::string_view inner
          = form.text.substr (1, form.text.size () - 2);
      std::size_t j = 0;
      std::size_t count = 0;
      while (true)
        {
          Form entry;
          if (!scan_form (inner, j, entry))
            {
              std::size_t end = j;
              skip_space (inner, end);
              if (end != inner.size ())
                return {};
              break;
            }
          if (entry.kind != FormKind::list)
            return {};
          SmtBinding binding;
          if (!parse_pair (entry.text, binding))
            return {};
          bindings.push_back (std::move (binding));
          ++count;
        }
      if (count == 0)
        return {};
    }
  return bindings;
}

inline std::string
wire_reason (std::string_view regular)
{
  std::size_t i = 0;
  while (true)
    {
      Form form;
      if (!scan_form (regular, i, form))
        return {};
      if (form.kind != FormKind::list)
        continue;
      std::string_view word;
      if (!first_word (form.text, word) || word != ":reason-unknown")
        continue;
      const std::string_view inner
          = form.text.substr (1, form.text.size () - 2);
      std::size_t j = 0;
      Form key;
      if (!scan_form (inner, j, key) || key.text != ":reason-unknown")
        continue;
      Form value;
      if (!scan_form (inner, j, value))
        continue;
      const std::string_view reason = trim (value.text);
      return std::string (reason.data (), reason.size ());
    }
}

inline constexpr std::string_view
options_used () noexcept
{
  return "set-option :produce-models true; set-option :print-success false; "
         "LogicMode::require_explicit; SyntaxMode::compatible; "
         "FileOutputPolicy::streams_only";
}
inline constexpr std::string_view
option_script () noexcept
{
  return "(set-option :produce-models true)\n"
         "(set-option :print-success false)\n";
}
inline constexpr std::string_view
category_name (smtlib2::ErrorCategory category) noexcept
{
  switch (category)
    {
    case smtlib2::ErrorCategory::unspecified:
      return "unspecified";
    case smtlib2::ErrorCategory::lexical:
      return "lexical";
    case smtlib2::ErrorCategory::syntax:
      return "syntax";
    case smtlib2::ErrorCategory::resource_limit:
      return "resource-limit";
    case smtlib2::ErrorCategory::semantic:
      return "semantic";
    case smtlib2::ErrorCategory::unsupported:
      return "unsupported";
    }
  return "invalid";
}
inline SmtStatus
error_status (smtlib2::ErrorCategory category) noexcept
{
  switch (category)
    {
    case smtlib2::ErrorCategory::unsupported:
      return SmtStatus::Unsupported;
    case smtlib2::ErrorCategory::resource_limit:
      return SmtStatus::Unknown;
    case smtlib2::ErrorCategory::lexical:
    case smtlib2::ErrorCategory::syntax:
      return SmtStatus::ParseError;
    case smtlib2::ErrorCategory::semantic:
    case smtlib2::ErrorCategory::unspecified:
      return SmtStatus::Error;
    }
  return SmtStatus::Error;
}
inline void
append_responses (std::string &regular,
                  const std::vector<smtlib2::Response> &replies)
{
  for (const auto &reply : replies)
    {
      if (reply.text.empty ())
        continue;
      if (!regular.empty ())
        regular += '\n';
      regular += reply.text;
    }
}
struct CheckSummary
{
  SmtStatus status = SmtStatus::ParseError;
  std::string diagnostic;
};
inline CheckSummary
summarize (const std::vector<smtlib2::Response> &replies)
{
  bool sat = false, unsat = false, unknown = false, malformed = false;
  for (const auto &reply : replies)
    {
      if (reply.kind != smtlib2::ResponseKind::check_result)
        continue;
      const auto *result = std::get_if<smtlib2::CheckResult> (&reply.payload);
      if (!result)
        {
          malformed = true;
          continue;
        }
      switch (*result)
        {
        case smtlib2::CheckResult::sat:
          sat = true;
          break;
        case smtlib2::CheckResult::unsat:
          unsat = true;
          break;
        case smtlib2::CheckResult::unknown:
          unknown = true;
          break;
        }
    }
  if (malformed)
    return { SmtStatus::ParseError, "malformed check-result payload" };
  if (unknown)
    return { SmtStatus::Unknown, "unknown" };
  if (sat && unsat)
    return { SmtStatus::ParseError, "conflicting check results" };
  if (sat)
    return { SmtStatus::Sat, {} };
  if (unsat)
    return { SmtStatus::Unsat, {} };
  return { SmtStatus::ParseError, "no check-sat result" };
}
inline constexpr bool
is_alpha (char c) noexcept
{
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
inline constexpr bool
is_digit (char c) noexcept
{
  return c >= '0' && c <= '9';
}
inline bool
simple_symbol (std::string_view name) noexcept
{
  if (name.empty () || !(is_alpha (name.front ()) || name.front () == '_'))
    return false;
  for (const char c : name)
    if (!(is_alpha (c) || is_digit (c) || c == '_'))
      return false;
  return true;
}
// Simple symbols are emitted bare; other safe names are quoted. This prevents
// a caller-supplied name from adding commands to the get-value query.
inline bool
wire_symbol (std::string_view name, std::string &out)
{
  if (name.empty ())
    return false;
  if (simple_symbol (name))
    {
      out.assign (name.data (), name.size ());
      return true;
    }
  for (const char c : name)
    if (c == '|' || c == '\\' || is_control (c))
      return false;
  out = "|";
  out.append (name.data (), name.size ());
  out += "|";
  return true;
}
inline SmtResponse
from_error (const smtlib2::Error &error, std::string regular,
            Provenance provenance)
{
  const SmtStatus status = error_status (error.category ());
  std::string diagnostic = "smtlib2::Error ";
  diagnostic.append (category_name (error.category ()).data (),
                     category_name (error.category ()).size ());
  diagnostic += ": ";
  diagnostic += error.what ();
  SmtResponse response
      = make_smt_response (status, std::move (regular), std::move (diagnostic),
                           std::move (provenance));
  if (status == SmtStatus::Unknown)
    {
      response.reason_unknown = "resource-limit: ";
      response.reason_unknown += error.what ();
    }
  return response;
}
inline SmtResponse
from_unexpected (std::string_view what, std::string regular,
                 Provenance provenance)
{
  std::string diagnostic = "in-process SMTLIB2 session failure: ";
  diagnostic.append (what.data (), what.size ());
  return make_smt_response (SmtStatus::TransportFailure, std::move (regular),
                            std::move (diagnostic), std::move (provenance));
}
inline void
demote (SmtResponse &response, SmtStatus status, std::string diagnostic)
{
  response.status = status;
  response.model.clear ();
  response.model_complete = false;
  response.reason_unknown.clear ();
  response.diagnostic = std::move (diagnostic);
}
} // namespace detail

// Explicit structural limits for one in-process session. `sat` bounds solver
// work, `max_variables` bounds declarations/bits and `reader` bounds script
// lexing. None of these is a wall-clock deadline; the caller chooses all
// three.
struct Limits
{
  smtlib2::SatLimits sat;
  std::size_t max_variables;
  smtlib2::Limits reader;

  explicit Limits (smtlib2::SatLimits sat_limits, std::size_t variables,
                   smtlib2::Limits reader_limits) noexcept
      : sat (sat_limits), max_variables (variables), reader (reader_limits)
  {
  }
};

namespace detail
{
inline Provenance
annotate (Provenance p, const Limits &limits)
{
  if (p.transport.empty ())
    p.transport = "smtlib2::Session/in-process";
  if (!p.options.empty ())
    p.options += ';';
  p.options.append (options_used ().data (), options_used ().size ());
  if (!p.bounds.empty ())
    p.bounds += ';';
  p.bounds
      += "max_variables=" + std::to_string (limits.max_variables)
         + ";sat.max_cnf_variables="
         + std::to_string (limits.sat.max_cnf_variables)
         + ";sat.max_cnf_literals="
         + std::to_string (limits.sat.max_cnf_literals) + ";sat.max_work="
         + std::to_string (limits.sat.max_work) + ";sat.max_depth="
         + std::to_string (limits.sat.max_depth) + ";reader.max_input_bytes="
         + std::to_string (limits.reader.max_input_bytes)
         + ";reader.max_tokens=" + std::to_string (limits.reader.max_tokens)
         + ";reader.max_depth=" + std::to_string (limits.reader.max_depth);
  return p;
}
} // namespace detail

class SessionTransport
{
  Limits limits_;

public:
  explicit SessionTransport (Limits limits) noexcept : limits_ (limits) {}

  const Limits &
  limits () const noexcept
  {
    return limits_;
  }
  static constexpr std::string_view
  options () noexcept
  {
    return detail::options_used ();
  }

  // Status-only request. No model names are known, so no model can be
  // complete and no fallback model is requested after an unknown result.
  SmtResponse
  execute (std::string_view script, Provenance provenance) const
  {
    return execute (script, std::span<const std::string>{},
                    std::move (provenance));
  }

  // Raw model request. Only sat plus exactly the requested raw bindings may
  // set model_complete. The caller still owns decoding, replay and proof.
  SmtResponse
  execute (std::string_view script, std::span<const std::string> model_names,
           Provenance provenance) const
  {
    const Provenance metadata
        = detail::annotate (std::move (provenance), limits_);
    std::string regular;
    try
      {
        smtlib2::Session session (limits_.max_variables, limits_.sat,
                                  smtlib2::LogicMode::require_explicit,
                                  smtlib2::SyntaxMode::compatible,
                                  smtlib2::FileOutputPolicy::streams_only);
        // These options are relied on by the model query. They are recorded
        // in Provenance::options and never choose a logic for the caller.
        detail::append_responses (
            regular,
            session.execute (detail::option_script (), limits_.reader));
        const auto replies = session.execute (script, limits_.reader);
        detail::append_responses (regular, replies);
        const detail::CheckSummary summary = detail::summarize (replies);
        SmtResponse response = make_smt_response (
            summary.status, regular, summary.diagnostic, metadata);
        if (summary.status == SmtStatus::Unknown)
          {
            const std::string reason = detail::wire_reason (regular);
            response.reason_unknown
                = reason.empty () ? summary.diagnostic : reason;
          }
        if (summary.status != SmtStatus::Sat || model_names.empty ())
          return response;

        std::vector<std::string> spellings;
        spellings.reserve (model_names.size ());
        for (const auto &name : model_names)
          {
            std::string spelling;
            if (!detail::wire_symbol (name, spelling))
              {
                detail::demote (response, SmtStatus::Error,
                                "invalid model name");
                return response;
              }
            for (const auto &previous : spellings)
              {
                if (previous == spelling)
                  {
                    detail::demote (response, SmtStatus::Error,
                                    "duplicate model name");
                    return response;
                  }
              }
            spellings.push_back (std::move (spelling));
          }
        std::string query = "(get-value (";
        for (const auto &spelling : spellings)
          {
            query += spelling;
            query += ' ';
          }
        query += "))\n";
        const auto value_replies = session.execute (query, limits_.reader);
        detail::append_responses (regular, value_replies);
        response.regular = regular;

        std::vector<SmtBinding> bindings;
        bool saw_values = false;
        for (const auto &reply : value_replies)
          {
            if (reply.kind != smtlib2::ResponseKind::values)
              continue;
            saw_values = true;
            std::vector<SmtBinding> parsed = detail::parse_values (reply.text);
            if (parsed.empty ())
              {
                detail::demote (response, SmtStatus::ParseError,
                                "malformed get-value reply");
                return response;
              }
            for (auto &binding : parsed)
              bindings.push_back (std::move (binding));
          }
        if (!saw_values)
          {
            detail::demote (response, SmtStatus::ParseError,
                            "missing get-value reply");
            return response;
          }
        std::vector<SmtBinding> ordered;
        ordered.reserve (model_names.size ());
        for (const auto &name : model_names)
          {
            std::size_t matches = 0;
            std::size_t found = 0;
            for (std::size_t k = 0; k < bindings.size (); ++k)
              {
                if (bindings[k].name == name)
                  {
                    ++matches;
                    found = k;
                  }
              }
            if (matches != 1)
              {
                detail::demote (response, SmtStatus::ParseError,
                                "missing or duplicated raw model binding");
                return response;
              }
            ordered.push_back (bindings[found]);
          }
        if (bindings.size () != model_names.size ())
          {
            detail::demote (response, SmtStatus::ParseError,
                            "unexpected extra raw model bindings");
            return response;
          }
        response.model = std::move (ordered);
        response.model_complete = true;
        return response;
      }
    catch (const smtlib2::Error &error)
      {
        return detail::from_error (error, std::move (regular), metadata);
      }
    catch (const std::exception &error)
      {
        return detail::from_unexpected (error.what (), std::move (regular),
                                        metadata);
      }
    catch (...)
      {
        return detail::from_unexpected ("unknown exception",
                                        std::move (regular), metadata);
      }
  }
};

} // namespace libstone::firestone::synth::smt_session
#endif // FIRESTONE_LIBSYNTH_SMTLIB2_SOLVER_HPP
