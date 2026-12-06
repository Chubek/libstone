#include "ltrace.hpp"

#include <ccamr/parser.hpp>
#include <bit>
#include <sstream>

namespace limestone::traceml::ccamr_frontend {
namespace {
using namespace ::ccamr;
using cesk_theta::Cell;
using Op = cesk_theta::Opcode;
using Code = Error::Code;
using Tok = TokenKind;

enum class Type { Int, Bool };
struct Local {
  size_t slot;
  Type type;
  bool readonly;
};
struct Staged {
  Type type;
  Cell value;
};

SourceLocation at(Span span) {
  return {span.begin.offset, span.begin.line, span.begin.column};
}

[[noreturn]] void reject(Span span, std::string message, Code code = Code::Unsupported) {
  throw Error{code, std::to_string(span.begin.line) + ":" + std::to_string(span.begin.column)
    + ": " + std::move(message)};
}

bool trace_directive(std::string_view name) {
  return name == "Trace" || name == "TraceGreen" || name == "TraceRed" || name == "TraceBlue";
}

const Function& find_entry(const Chunk& chunk, std::string_view entry) {
  const Function* result = nullptr;
  for (const auto& stmt : chunk.body.statements) {
    const Function* candidate = nullptr;
    if (const auto* f = stmt->get<FunctionDeclStmt>(); f && !f->has_method &&
          f->path.size() == 1 && f->path.front() == entry)
      candidate = f->function.get();
    else if (const auto* local = stmt->get<LocalFunctionStmt>(); local && local->name == entry)
      candidate = local->function.get();
    if (!candidate && !stmt->get<EmptyStmt>())
      reject(stmt->span, "trace unit must contain only the selected entry definition");
    if (candidate) {
      if (result) reject(stmt->span, "ambiguous trace entry", Code::Conflict);
      result = candidate;
    }
  }
  if (!result) reject(chunk.span, "trace entry not found: " + std::string(entry), Code::NotFound);
  if (result->vararg || result->method || result->return_type_hint ||
      std::any_of(result->params.begin(), result->params.end(),
                  [](const auto& p) { return p.type_hint.has_value(); }))
    reject(result->span, "trace entries require fixed, untyped scalar parameters");
  return *result;
}

std::map<std::string, Role, std::less<>> roles_for(const Chunk& chunk, std::string_view entry) {
  std::map<std::string, Role, std::less<>> roles;
  bool annotated = false;
  std::unordered_set<std::string> seen;
  for (const auto& d : chunk.directives) {
    if (!trace_directive(d.name) || d.target != entry)
      reject(d.span, "unexpected directive or target: " + d.name);
    if (!seen.insert(d.name).second)
      reject(d.span, "duplicate trace directive: " + d.name, Code::Conflict);
    // Restrict declarations to the front of the translation unit. Names
    // are exact labels, not lookups through Lua's environment.
    for (const auto& stmt : chunk.body.statements)
      if (!stmt->get<EmptyStmt>() && stmt->span.begin.offset < d.span.end.offset)
        reject(d.span, "trace directives must precede the entry definition");
    if (d.name == "Trace") {
      if (!d.params.empty()) reject(d.span, "Trace takes no parameters");
      annotated = true;
      continue;
    }
    const auto role = d.name == "TraceGreen" ? Role::Green :
      d.name == "TraceBlue" ? Role::Blue : Role::Red;
    for (const auto& name : d.params)
      if (!roles.emplace(name, role).second)
        reject(d.span, "parameter has more than one trace role: " + name, Code::Conflict);
  }
  if (!annotated)
    reject(chunk.span, "missing {!Trace#" + std::string(entry) + "}", Code::InvalidArgument);
  return roles;
}

bool intrinsic(const Expr& expr, std::string_view member) {
  const auto* call = expr.get<CallExpr>();
  if (!call) return false;
  const auto* index = call->callee->get<IndexExpr>();
  if (!index || !index->dot) return false;
  const auto* base = index->object->get<NameExpr>();
  const auto* key = index->key->get<StringLit>();
  return base && key && base->name == "ltrace" && key->bytes == member;
}

struct Binary {
  Op op;
  Type result;
};
Binary binary(Tok tok, Type l, Type r, Span span) {
  if (tok == Tok::eq || tok == Tok::ne) return {tok == Tok::eq ? Op::Eq : Op::Ne, Type::Bool};
  if (l != Type::Int || r != Type::Int) reject(span, "operator requires integer operands");
  switch (tok) {
    case Tok::plus: return {Op::Add, Type::Int};
    case Tok::minus: return {Op::Sub, Type::Int};
    case Tok::star: return {Op::Mul, Type::Int};
    case Tok::amp: return {Op::BitAnd, Type::Int};
    case Tok::tilde: return {Op::BitXor, Type::Int};
    case Tok::pipe: return {Op::BitOr, Type::Int};
    case Tok::lt: return {Op::Lt, Type::Bool};
    case Tok::le: return {Op::Le, Type::Bool};
    case Tok::gt: return {Op::Gt, Type::Bool};
    case Tok::ge: return {Op::Ge, Type::Bool};
    default: reject(span, std::string("unsupported trace operator: ") + to_string(tok));
  }
}

Cell fold(Op op, Cell a, Cell b) {
  const auto x = static_cast<uint64_t>(a), y = static_cast<uint64_t>(b);
  switch (op) {
    case Op::Add: return std::bit_cast<Cell>(x + y);
    case Op::Sub: return std::bit_cast<Cell>(x - y);
    case Op::Mul: return std::bit_cast<Cell>(x * y);
    case Op::BitAnd: return std::bit_cast<Cell>(x & y);
    case Op::BitXor: return std::bit_cast<Cell>(x ^ y);
    case Op::BitOr: return std::bit_cast<Cell>(x | y);
    case Op::Eq: return a == b;
    case Op::Ne: return a != b;
    case Op::Lt: return a < b;
    case Op::Le: return a <= b;
    case Op::Gt: return a > b;
    case Op::Ge: return a >= b;
    default: throw Error{Code::Internal, "unknown staged operation"};
  }
}

struct Builder {
  Module out;
  std::vector<std::map<std::string, Local, std::less<>>> scopes{1};
  std::map<std::string, Role, std::less<>> roles;
  std::vector<std::vector<size_t>> break_targets;
  std::optional<Type> return_type;
  size_t red_count = 0;

  size_t emit(Op op, Span span, Cell a = 0, Cell b = 0) {
    const auto pc = out.tape.size();
    out.tape.push_back({op, a, b});
    out.source.push_back(at(span));
    return pc;
  }
  Cell here() const { return static_cast<Cell>(out.tape.size()); }
  const Local* local(const std::string& name) const {
    for (auto it = scopes.rbegin(); it != scopes.rend(); ++it)
      if (auto var = it->find(name); var != it->end()) return &var->second;
    return nullptr;
  }
  void reserve_name(std::string_view name, Span span) const {
    if (name == "ltrace" || name == "_ENV") reject(span, "reserved trace binding");
  }
  bool is_role(const std::string& name, Role r) const {
    const auto role = roles.find(name);
    return role != roles.end() && role->second == r;
  }
  void add_param(const Param& p) {
    reserve_name(p.name, p.span);
    const auto role = roles.find(p.name);
    if (role == roles.end()) reject(p.span, "parameter has no trace role: " + p.name);
    if (std::any_of(out.parameters.begin(), out.parameters.end(),
                    [&](auto& known) { return known.name == p.name; }))
      reject(p.span, "duplicate parameter: " + p.name, Code::Conflict);
    out.parameters.push_back({p.name, role->second, at(p.span)});
    if (role->second == Role::Red) {
      if (out.specialization.contains(p.name)) reject(p.span, "red parameter cannot be specialized");
      scopes.front().emplace(p.name, Local{red_count++, Type::Int, false});
      ++out.slots;
    } else if (!out.specialization.contains(p.name)) {
      reject(p.span, "missing specialization argument: " + p.name, Code::InvalidArgument);
    }
  }
  Staged stage(const Expr& expr) const {
    if (const auto* e = expr.get<IntLit>()) return {Type::Int, e->value};
    if (const auto* e = expr.get<BoolLit>()) return {Type::Bool, e->value};
    if (const auto* e = expr.get<ParenExpr>()) return stage(*e->inner);
    if (const auto* e = expr.get<NameExpr>(); e && !local(e->name) && is_role(e->name, Role::Blue))
      return {Type::Int, out.specialization.at(e->name)};
    if (const auto* e = expr.get<UnaryExpr>()) {
      const auto a = stage(*e->operand);
      if (e->op == Tok::kw_not) return {Type::Bool, a.type == Type::Bool && !a.value};
      if (a.type != Type::Int) reject(expr.span, "staged unary operator requires an integer");
      if (e->op == Tok::minus) return {Type::Int, fold(Op::Sub, 0, a.value)};
      if (e->op == Tok::tilde) return {Type::Int, fold(Op::BitXor, -1, a.value)};
    }
    if (const auto* e = expr.get<BinaryExpr>()) {
      const auto l = stage(*e->lhs), r = stage(*e->rhs);
      const auto b = binary(e->op, l.type, r.type, expr.span);
      if (l.type != r.type)
        return {Type::Bool, b.op == Op::Ne};
      return {b.result, fold(b.op, l.value, r.value)};
    }
    reject(expr.span, "stage accepts pure scalar expressions over blue inputs and literals");
  }
  Type emit_binary(Tok token, Type l, Type r, Span span) {
    const auto b = binary(token, l, r, span);
    if (l != r) {
      // Lua equality distinguishes booleans from integers even though CESK
      // represents both as raw cells here.
      emit(Op::Drop, span);
      emit(Op::Drop, span);
      emit(Op::Constant, span, b.op == Op::Ne);
    } else {
      emit(b.op, span);
    }
    return b.result;
  }
  Type expression(const Expr& expr) {
    if (const auto* e = expr.get<ParenExpr>()) return expression(*e->inner);
    if (const auto* e = expr.get<IntLit>()) {
      emit(Op::Constant, expr.span, e->value);
      return Type::Int;
    }
    if (const auto* e = expr.get<BoolLit>()) {
      emit(Op::Constant, expr.span, e->value);
      return Type::Bool;
    }
    if (const auto* e = expr.get<NameExpr>()) {
      if (const auto* v = local(e->name)) {
        emit(Op::Load, expr.span, static_cast<Cell>(v->slot));
        return v->type;
      }
      if (is_role(e->name, Role::Green)) {
        emit(Op::Constant, expr.span, out.specialization.at(e->name));
        return Type::Int;
      }
      if (is_role(e->name, Role::Blue))
        reject(expr.span, "blue parameter may only be read inside ltrace.stage");
      reject(expr.span, "unresolved scalar binding: " + e->name);
    }
    if (const auto* e = expr.get<UnaryExpr>()) {
      const auto t = expression(*e->operand);
      if (e->op == Tok::kw_not) {
        if (t == Type::Int) {
          emit(Op::Drop, expr.span);
          emit(Op::Constant, expr.span, 0);
        } else {
          emit(Op::Constant, expr.span, 0);
          emit(Op::Eq, expr.span);
        }
        return Type::Bool;
      }
      if (t == Type::Int && e->op == Tok::minus) {
        emit(Op::Neg, expr.span);
        return Type::Int;
      }
      if (t == Type::Int && e->op == Tok::tilde) {
        emit(Op::Constant, expr.span, -1);
        emit(Op::BitXor, expr.span);
        return Type::Int;
      }
      reject(expr.span, "unsupported unary operator or operand type");
    }
    if (const auto* e = expr.get<BinaryExpr>()) {
      const auto l = expression(*e->lhs);
      if (e->op == Tok::kw_and || e->op == Tok::kw_or) {
        // This subset permits only boolean operands for short circuiting.
        if (l != Type::Bool) reject(expr.span, "short circuit requires boolean operands");
        emit(Op::Dup, expr.span);
        emit(Op::Test, expr.span);
        const auto branch = emit(Op::Branch, expr.span);
        const auto rhs = here();
        emit(Op::Drop, expr.span);
        const auto r = expression(*e->rhs);
        if (r != Type::Bool) reject(expr.span, "short circuit requires boolean operands");
        const auto end = here();
        out.tape[branch].operand = e->op == Tok::kw_and ? rhs : end;
        out.tape[branch].alternative = e->op == Tok::kw_and ? end : rhs;
        return Type::Bool;
      }
      const auto r = expression(*e->rhs);
      return emit_binary(e->op, l, r, expr.span);
    }
    if (intrinsic(expr, "load")) {
      const auto& args = expr.get<CallExpr>()->args;
      const auto* name = args.size() == 1 ? args.front()->get<NameExpr>() : nullptr;
      if (!name || !local(name->name))
        reject(expr.span, "ltrace.load takes one VM binding");
      return expression(*args.front());
    }
    if (intrinsic(expr, "op")) {
      const auto& args = expr.get<CallExpr>()->args;
      const auto* name = args.size() == 3 ? args.front()->get<StringLit>() : nullptr;
      if (!name) reject(expr.span, "ltrace.op takes a literal opcode name and two operands");
      const auto l = expression(*args[1]);
      const auto r = expression(*args[2]);
      constexpr std::pair<std::string_view, Tok> operations[] = {
        {"Add", Tok::plus}, {"Sub", Tok::minus}, {"Mul", Tok::star},
        {"BitAnd", Tok::amp}, {"BitOr", Tok::pipe}, {"BitXor", Tok::tilde},
        {"Lt", Tok::lt}, {"Le", Tok::le}, {"Gt", Tok::gt}, {"Ge", Tok::ge},
        {"Eq", Tok::eq}, {"Ne", Tok::ne},
      };
      for (const auto& [opcode, token] : operations) {
        if (opcode != name->bytes) continue;
        return emit_binary(token, l, r, expr.span);
      }
      reject(expr.span, "opcode is not a supported scalar instruction: " + name->bytes);
    }
    if (intrinsic(expr, "stage")) {
      const auto& args = expr.get<CallExpr>()->args;
      if (args.size() != 1) reject(expr.span, "ltrace.stage takes one expression");
      const auto value = stage(*args.front());
      emit(Op::Constant, expr.span, value.value);
      return value.type;
    }
    reject(expr.span, "unsupported trace expression");
  }
  size_t test(const Expr& expr) {
    const bool guard = intrinsic(expr, "guard");
    const Expr* tested = &expr;
    if (guard) {
      const auto& args = expr.get<CallExpr>()->args;
      if (args.size() != 1) reject(expr.span, "ltrace.guard takes one condition");
      tested = args.front().get();
    }
    if (expression(*tested) != Type::Bool) reject(expr.span, "expected a boolean condition");
    emit(Op::Test, expr.span);
    const auto branch = emit(Op::Branch, expr.span);
    if (guard) out.explicit_guards.push_back(branch);
    return branch;
  }
  bool block(const Block& b, size_t start = 0) {
    scopes.emplace_back();
    bool can_fall_through = true;
    for (size_t i = start; i < b.statements.size(); ++i)
      can_fall_through = statement(*b.statements[i]) && can_fall_through;
    scopes.pop_back();
    return can_fall_through;
  }
  bool statement(const Stmt& stmt) {
    if (stmt.get<EmptyStmt>()) return true;
    if (const auto* s = stmt.get<LocalStmt>()) {
      if (s->names.size() != 1 || s->values.size() != 1 || s->names.front().type_hint ||
          s->names.front().attr == LocalAttr::close)
        reject(stmt.span, "only one initialized scalar local without a type hint is supported");
      const auto& name = s->names.front();
      reserve_name(name.name, name.span);
      const auto t = expression(*s->values.front());
      const auto slot = out.slots++;
      emit(Op::Store, stmt.span, static_cast<Cell>(slot));
      scopes.back().insert_or_assign(name.name, Local{slot, t, name.attr == LocalAttr::const_});
      return true;
    }
    if (const auto* s = stmt.get<CallStmt>(); s && intrinsic(*s->call, "store")) {
      const auto& args = s->call->get<CallExpr>()->args;
      const auto* name = args.size() == 2 ? args.front()->get<NameExpr>() : nullptr;
      const auto* v = name ? local(name->name) : nullptr;
      if (!v || v->readonly) reject(stmt.span, "ltrace.store requires a mutable VM scalar and a value");
      if (expression(*args[1]) != v->type) reject(stmt.span, "ltrace.store changes scalar type");
      emit(Op::Store, stmt.span, static_cast<Cell>(v->slot));
      return true;
    }
    if (const auto* s = stmt.get<AssignStmt>()) {
      if (s->targets.size() != 1 || s->values.size() != 1 || !s->targets.front()->get<NameExpr>())
        reject(stmt.span, "expected one scalar assignment");
      const auto& name = s->targets.front()->get<NameExpr>()->name;
      const auto* v = local(name);
      if (!v || v->readonly) reject(stmt.span, "assignment requires a mutable VM scalar: " + name);
      if (expression(*s->values.front()) != v->type) reject(stmt.span, "assignment changes scalar type");
      emit(Op::Store, stmt.span, static_cast<Cell>(v->slot));
      return true;
    }
    if (const auto* s = stmt.get<IfStmt>()) {
      std::vector<size_t> ends;
      bool falls = !s->else_body;
      for (const auto& clause : s->clauses) {
        const auto b = test(*clause.cond);
        out.tape[b].operand = here();
        if (block(clause.body)) {
          falls = true;
          ends.push_back(emit(Op::Jump, clause.span));
        }
        out.tape[b].alternative = here();
      }
      if (s->else_body) falls = block(*s->else_body) || falls;
      for (auto j : ends) out.tape[j].operand = here();
      return falls;
    }
    if (const auto* s = stmt.get<DoStmt>()) return block(s->body);
    if (const auto* s = stmt.get<WhileStmt>()) {
      const auto head = here();
      size_t start = 0;
      const auto& statements = s->body.statements;
      if (!statements.empty()) {
        const auto* call = statements.front()->get<CallStmt>();
        if (call && intrinsic(*call->call, "merge")) {
          if (!call->call->get<CallExpr>()->args.empty()) reject(call->call->span, "ltrace.merge takes no arguments");
          out.merge_points.push_back(static_cast<size_t>(head));
          ++start;
        }
      }
      const auto b = test(*s->cond);
      out.tape[b].operand = here();
      break_targets.emplace_back();
      if (block(s->body, start)) emit(Op::Jump, stmt.span, head);
      out.tape[b].alternative = here();
      for (auto j : break_targets.back()) out.tape[j].operand = here();
      break_targets.pop_back();
      return true;
    }
    if (stmt.get<BreakStmt>()) {
      if (break_targets.empty()) reject(stmt.span, "break outside translated loop");
      break_targets.back().push_back(emit(Op::Jump, stmt.span));
      return false;
    }
    if (const auto* s = stmt.get<ReturnStmt>()) {
      if (s->values.size() != 1) reject(stmt.span, "expected exactly one scalar result");
      const auto type = expression(*s->values.front());
      if (return_type && type != *return_type) reject(stmt.span, "inconsistent result type");
      return_type = type;
      emit(Op::Stop, stmt.span);
      return false;
    }
    reject(stmt.span, "unsupported trace statement (ltrace.merge must be first in a while body)");
  }
  void prologue(Span span) {
    auto body = std::move(out.tape);
    auto sources = std::move(out.source);
    out.tape.clear();
    out.source.clear();
    for (size_t i = 0; i < red_count; ++i) emit(Op::Bind, span);
    for (size_t i = red_count; i < out.slots; ++i) {
      emit(Op::Constant, span);
      emit(Op::Bind, span);
    }
    const auto offset = here();
    for (auto& i : body) {
      if (i.opcode == Op::Load || i.opcode == Op::Store)
        i.operand = static_cast<Cell>(out.slots) - 1 - i.operand;
      if (i.opcode == Op::Jump || i.opcode == Op::Branch) i.operand += offset;
      if (i.opcode == Op::Branch) i.alternative += offset;
    }
    for (auto& p : out.merge_points) p += static_cast<size_t>(offset);
    for (auto& p : out.explicit_guards) p += static_cast<size_t>(offset);
    std::sort(out.explicit_guards.begin(), out.explicit_guards.end());
    out.tape.insert(out.tape.end(), body.begin(), body.end());
    out.source.insert(out.source.end(), sources.begin(), sources.end());
  }
};

} // namespace

Result<Module> lower(std::string_view source, std::string_view function,
                     const Bindings& specialization) {
  try {
    const auto ast = ::ccamr::parse(source);
    const auto& entry = find_entry(ast, function);
    Builder b;
    b.out.function = function;
    b.out.specialization = specialization;
    b.roles = roles_for(ast, function);
    for (const auto& p : entry.params) b.add_param(p);
    if (b.roles.size() != b.out.parameters.size() ||
        b.out.parameters.size() != b.red_count + specialization.size())
      reject(entry.span, "unknown trace role or specialization name", Code::InvalidArgument);
    if (b.block(entry.body) || !b.return_type)
      reject(entry.span, "trace entry may fall through without a scalar result");
    b.out.returns_boolean = *b.return_type == Type::Bool;
    // Unreachable code after control transfer can contain forward edges to
    // the end. Reject rather than give such edges a fabricated return value.
    for (const auto& i : b.out.tape) {
      const auto n = static_cast<Cell>(b.out.tape.size());
      if (((i.opcode == Op::Jump || i.opcode == Op::Branch) && i.operand == n) ||
          (i.opcode == Op::Branch && i.alternative == n))
        reject(entry.span, "unreachable code has an unresolved control-flow edge");
    }
    b.prologue(entry.span);
    if (auto valid = ltrace::validate(b.out); !valid) return Result<Module>::err(valid.error());
    return Result<Module>::ok(std::move(b.out));
  } catch (const Error& e) {
    return Result<Module>::err(e);
  } catch (const ::ccamr::Error& e) {
    const auto pos = e.where().begin;
    return Result<Module>::err({e.category() == ::ccamr::ErrorCategory::limit ?
      Code::ResourceLimit : Code::Parse, std::to_string(pos.line) + ":" +
      std::to_string(pos.column) + ": " + e.what()});
  } catch (const std::bad_alloc&) {
    return Result<Module>::err({Code::ResourceLimit, "CCAMR trace lowering ran out of memory"});
  }
}

Result<cesk_theta::ExecutionResult> execute(const Module& m, const Bindings& red,
                                           cesk_theta::ExecutionOptions options) {
  using R = Result<cesk_theta::ExecutionResult>;
  if (auto valid = ltrace::validate(m); !valid) return R::err(valid.error());
  std::vector<Cell> inputs;
  for (auto it = m.parameters.rbegin(); it != m.parameters.rend(); ++it)
    if (it->role == Role::Red) {
      const auto found = red.find(it->name);
      if (found == red.end()) return R::err({Code::InvalidArgument, "missing red input: " + it->name});
      inputs.push_back(found->second);
    }
  if (inputs.size() != red.size()) return R::err({Code::InvalidArgument, "unexpected red input"});
  options.trace_header = [merges = m.merge_points, prior = std::move(options.trace_header)](size_t pc) {
    return std::binary_search(merges.begin(), merges.end(), pc) && (!prior || prior(pc));
  };
  return cesk_theta::execute(m.tape, inputs, options);
}

std::string print(const Module& m) {
  std::ostringstream s;
  s << "(cesk-theta-ccamr-v1 " << m.function << "\n  (parameters";
  for (const auto& p : m.parameters) {
    s << " (" << p.name << ' ' << (p.role == Role::Green ? "green" :
      p.role == Role::Blue ? "blue" : "red");
    if (const auto it = m.specialization.find(p.name); it != m.specialization.end()) s << ' ' << it->second;
    s << ')';
  }
  s << ")\n  (merges";
  for (auto pc : m.merge_points) s << ' ' << pc;
  s << ")\n  (explicit-guards";
  for (auto pc : m.explicit_guards) s << ' ' << pc;
  s << ")\n  (tape\n";
  for (size_t pc = 0; pc < m.tape.size(); ++pc) {
    const auto& ins = m.tape[pc];
    s << "    (" << pc << ' ' << ltrace::opcode_name(ins.opcode) << ' ' << ins.operand
      << ' ' << ins.alternative << ')';
    if (pc < m.source.size()) s << " ; " << m.source[pc].line << ':' << m.source[pc].column;
    s << '\n';
  }
  s << "  ))\n";
  return s.str();
}

} // namespace limestone::traceml::ccamr_frontend
