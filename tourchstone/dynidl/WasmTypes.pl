package Tourchstone::DynIDL::WasmTypes;
use strict;
use warnings;

my %core_type = (
    i32 => 'i32', u32 => 'i32', i64 => 'i64', u64 => 'i64',
    f32 => 'f32', f64 => 'f64',
);

sub core_type {
    my ($type, $where) = @_;
    return $core_type{$type} // die "wasm-types: $where uses '$type', which has no core numeric type mapping; use wit for component interfaces\n";
}

sub {
    my ($sdk) = @_;
    $sdk->register(generator => 'wasm-types' => sub {
        my ($model) = @_;
        die "wasm-types: records require an interface target such as wit\n" if @{$model->{records}};
        my $text = '(module $' . $model->{name} . "\n";
        for my $method (@{$model->{methods}}) {
            my $name = $method->{name};
            my @params = map { core_type($_->{type}, "$name parameter $_->{name}") } @{$method->{args}};
            my $result = core_type($method->{type}, "$name result");
            my $params = @params ? ' (param ' . join(' ', @params) . ')' : '';
            $text .= '  (type $' . $name . " (func$params (result $result)))\n";
        }
        return {kind => 'wasm-types', data => $text . ")\n", marker => ';;'};
    });
};
