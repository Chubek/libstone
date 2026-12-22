package require millstone::graph 0.1
proc check {condition} {if {![uplevel 1 [list expr $condition]]} {error "failed: $condition"}}
check {[millstone::graph toposort 4 {{0 1} {0 2} {1 3} {2 3}}] eq {0 1 2 3}}
check {[millstone::graph bfs 5 {{0 2} {2 3} {0 1}} 0] eq {0 1 2 3}}
check {[millstone::graph toposort 0 {}] eq {}}
check {[catch {millstone::graph toposort 2 {{0 1} {1 0}}}] == 1}
check {[catch {millstone::graph bfs 3 {{0 4}} 0}] == 1}
check {[catch {millstone::graph toposort 10000000 {}}] == 1}
check {[millstone::graph reverse 4 {{0 1} {0 2} {3 1}}] eq {{1 0} {1 3} {2 0}}}
check {[millstone::graph reverse 0 {}] eq {}}
