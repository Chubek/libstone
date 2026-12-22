#include <quoinstone/tex.hpp>
int run_cli(int,char**,quoinstone::tex::Engine);
int main(int argc,char** argv){return run_cli(argc,argv,quoinstone::tex::make_engine());}
