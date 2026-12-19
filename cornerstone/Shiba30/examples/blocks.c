#define SCALE(x) ((x) * 2)
constexpr int base = SCALE(21);

#begin(Lua, Sink=STDOUT)
print("constexpr unsigned prior_nodes = " .. shiba.count .. ";")
print('const char *first_kind = "' .. shiba.kind(0) .. '";')
#end(Lua)

#begin(Tcl)
puts "constexpr unsigned next_nodes = $shiba_count;"
#end(Tcl)

int main(void) {
    return base != 42;
}
