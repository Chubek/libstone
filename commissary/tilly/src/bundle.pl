use strict;
use warnings;
if (@ARGV >= 2 && $ARGV[0] eq "--output") { shift; my $path=shift; open STDOUT, ">", $path or die "$path: $!"; }
print "extern const char libraries[] = R\"tilly(";
print "local modules = {}\n";
for my $file (@ARGV) {
    open my $in, '<', $file or die "$file: $!";
    local $/;
    my $code = <$in>;
    if ($file =~ /schema\.json\@v1$/) { print qq{)tilly";\nextern const char manifest_schema[] = R"schema($code)schema";\n}; last; }
    if ($file =~ m{src/pass.lua$}) {
        print ")tilly\";\nextern const char driver[] = R\"tilly($code";
        next;
    }
    $file =~ m{((?:std|symbols)/.*)\.lua$} or die "unexpected module $file";
    my $name = $1;
    $name =~ s{/}{.}g;
    $name =~ s/^symbols\./symbols.literals./;
    print "modules['$name'] = (function()\n$code\nend)()\n";
}
