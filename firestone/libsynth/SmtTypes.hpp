#ifndef FIRESTONE_LIBSYNTH_SMT_TYPES_HPP
#define FIRESTONE_LIBSYNTH_SMT_TYPES_HPP

#include "common.hpp"

#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace libstone::firestone::synth::smt_wire
{

// Raw SMT-LIB wire classification only. This header does not select a logic,
// start a solver, invent option values, decode typed model values or decide
// proof status. The caller supplies the wire text and the provenance; only a
// transport that knows its requested model names may mark a model complete.
namespace detail
{
enum class PieceKind
{
  atom,
  list,
  string,
  quoted
};
struct Piece
{
  PieceKind kind = PieceKind::atom;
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

// SMT-LIB strings quote an interior quote by doubling it. Quoted symbols
// cannot contain a pipe or a backslash. These scanners are lexical only: no
// Boolean, bit-vector, arithmetic or other value interpretation occurs here.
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

// Read one top-level lexically complete wire unit. A failed scanner leaves the
// cursor unchanged so a caller can distinguish trailing junk from clean EOF.
inline bool
scan_piece (std::string_view text, std::size_t &i, Piece &out) noexcept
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
      out = Piece{ PieceKind::string, text.substr (start, j - start) };
      i = j;
      return true;
    }
  if (c == '|')
    {
      std::size_t j = i;
      if (!scan_quoted (text, j))
        return false;
      out = Piece{ PieceKind::quoted, text.substr (start, j - start) };
      i = j;
      return true;
    }
  if (c == '(')
    {
      std::size_t j = i;
      if (!scan_list (text, j))
        return false;
      out = Piece{ PieceKind::list, text.substr (start, j - start) };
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
  out = Piece{ PieceKind::atom, text.substr (start, j - start) };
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
  Piece piece;
  if (!scan_piece (list, i, piece))
    return false;
  word = piece.text;
  return !word.empty ();
}
inline bool
reserved_name (std::string_view name) noexcept
{
  return name.empty () || name.front () == ':' || name == "error"
         || name == "assert" || name == "check-sat"
         || name == "check-sat-assuming" || name == "declare-const"
         || name == "declare-fun" || name == "declare-sort"
         || name == "define-fun" || name == "define-sort"
         || name == "get-value" || name == "get-model" || name == "get-info"
         || name == "get-option" || name == "get-proof" || name == "set-logic"
         || name == "set-option" || name == "set-info" || name == "push"
         || name == "pop" || name == "reset" || name == "exit";
}
inline bool
neutral_atom (std::string_view atom) noexcept
{
  return atom == "sat" || atom == "unsat" || atom == "unknown"
         || atom == "unsupported" || atom == "success" || atom == "true"
         || atom == "false";
}

// Parse exactly one (name raw-value) form. The value may itself be an atom,
// string, quoted symbol or nested form; its spelling is preserved verbatim.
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
      if (inner[i] == '(' || inner[i] == ')' || inner[i] == '"')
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
  if (reserved_name (name))
    return false;
  Piece value;
  if (!scan_piece (inner, i, value))
    return false;
  std::size_t after = i;
  skip_space (inner, after);
  if (after != inner.size ())
    return false;
  const std::string_view raw = trim (value.text);
  if (raw.empty ())
    return false;
  out = SmtBinding{ std::string (name), std::string (raw) };
  return true;
}

inline std::string
raw_reason (std::string_view list)
{
  if (list.size () < 2 || list.front () != '(' || list.back () != ')')
    return {};
  const std::string_view inner = list.substr (1, list.size () - 2);
  std::size_t i = 0;
  Piece key;
  if (!scan_piece (inner, i, key) || key.text != ":reason-unknown")
    return {};
  Piece value;
  if (!scan_piece (inner, i, value))
    return {};
  return std::string (trim (value.text));
}
inline bool
has_error_form (std::string_view text) noexcept
{
  std::size_t i = 0;
  while (true)
    {
      Piece piece;
      if (!scan_piece (text, i, piece))
        return false;
      if (piece.kind == PieceKind::list)
        {
          std::string_view word;
          if (first_word (piece.text, word) && word == "error")
            return true;
        }
    }
}
} // namespace detail

// Extract raw (name raw-value) pairs from model/value wire text. Status atoms
// and comments are skipped; malformed, command or (error ...) forms yield no
// bindings. No typed value is decoded and no binding is synthesized.
inline std::vector<SmtBinding>
parse_model (std::string_view regular)
{
  std::vector<SmtBinding> bindings;
  std::size_t i = 0;
  while (true)
    {
      detail::Piece piece;
      if (!detail::scan_piece (regular, i, piece))
        {
          std::size_t end = i;
          detail::skip_space (regular, end);
          if (end != regular.size ())
            return {};
          break;
        }
      if (piece.kind == detail::PieceKind::atom
          && detail::neutral_atom (piece.text))
        continue;
      if (piece.kind != detail::PieceKind::list)
        return {};

      SmtBinding direct;
      if (detail::parse_pair (piece.text, direct))
        {
          bindings.push_back (std::move (direct));
          continue;
        }
      // A get-value reply wraps its pairs in one outer list.
      const std::string_view inner
          = piece.text.substr (1, piece.text.size () - 2);
      std::size_t j = 0;
      std::size_t count = 0;
      while (true)
        {
          detail::Piece entry;
          if (!detail::scan_piece (inner, j, entry))
            {
              std::size_t end = j;
              detail::skip_space (inner, end);
              if (end != inner.size ())
                return {};
              break;
            }
          if (entry.kind != detail::PieceKind::list)
            return {};
          SmtBinding binding;
          if (!detail::parse_pair (entry.text, binding))
            return {};
          bindings.push_back (std::move (binding));
          ++count;
        }
      if (count == 0)
        return {};
    }
  return bindings;
}

// Classify raw wire text. An error form, unsupported reply, unknown reply,
// malformed reply or empty reply is never promoted to sat/unsat. Raw pairs
// found under sat are preserved, but model_complete stays false: only a
// transport that knows the requested names can establish completeness.
inline SmtResponse
classify (std::string_view regular, std::string_view diagnostic,
          Provenance provenance)
{
  SmtResponse response
      = make_smt_response (SmtStatus::Unknown, std::string (regular),
                           std::string (diagnostic), std::move (provenance));
  bool sat = false, unsat = false, unknown = false, unsupported = false;
  bool error = false, malformed = false;
  std::size_t units = 0;
  std::string reason;
  std::vector<SmtBinding> model;
  std::size_t i = 0;
  while (true)
    {
      detail::Piece piece;
      if (!detail::scan_piece (regular, i, piece))
        {
          std::size_t end = i;
          detail::skip_space (regular, end);
          if (end != regular.size ())
            malformed = true;
          break;
        }
      ++units;
      if (piece.kind == detail::PieceKind::atom)
        {
          if (piece.text == "sat")
            sat = true;
          else if (piece.text == "unsat")
            unsat = true;
          else if (piece.text == "unknown")
            unknown = true;
          else if (piece.text == "unsupported")
            unsupported = true;
          else if (!detail::neutral_atom (piece.text))
            malformed = true;
          continue;
        }
      if (piece.kind != detail::PieceKind::list)
        continue;
      std::string_view word;
      if (!detail::first_word (piece.text, word))
        {
          malformed = true;
          continue;
        }
      if (word == "error")
        {
          error = true;
          continue;
        }
      if (!word.empty () && word.front () == ':')
        {
          const std::string found = detail::raw_reason (piece.text);
          if (!found.empty ())
            reason = std::move (found);
          continue;
        }
      std::vector<SmtBinding> pairs = parse_model (piece.text);
      model.insert (model.end (), std::make_move_iterator (pairs.begin ()),
                    std::make_move_iterator (pairs.end ()));
    }
  if (detail::has_error_form (diagnostic))
    error = true;
  if (detail::trim (diagnostic) == "unsupported")
    unsupported = true;
  if (units == 0)
    malformed = true;

  if (error)
    response.status = SmtStatus::Error;
  else if (unsupported)
    response.status = SmtStatus::Unsupported;
  else if (malformed)
    response.status = SmtStatus::ParseError;
  else if (unknown)
    response.status = SmtStatus::Unknown;
  else if (sat && unsat)
    response.status = SmtStatus::ParseError;
  else if (sat)
    response.status = SmtStatus::Sat;
  else if (unsat)
    response.status = SmtStatus::Unsat;
  else
    response.status = SmtStatus::ParseError;

  if (response.status == SmtStatus::Sat)
    response.model = std::move (model);
  else
    response.model.clear ();
  response.model_complete = false;
  if (response.status == SmtStatus::Unknown)
    {
      if (!reason.empty ())
        response.reason_unknown = std::move (reason);
      else if (!detail::trim (diagnostic).empty ())
        response.reason_unknown = std::string (detail::trim (diagnostic));
      else
        response.reason_unknown = "unknown";
    }
  return response;
}

} // namespace libstone::firestone::synth::smt_wire
#endif // FIRESTONE_LIBSYNTH_SMT_TYPES_HPP
