package Tourchstone::DynIDL::PythonStubs;
use strict;
use warnings;

my %primitive_type = (
    i32 => 'int', u32 => 'int', i64 => 'int', u64 => 'int',
    f32 => 'float', f64 => 'float', bool => 'bool',
    string => 'str', bytes => 'bytes',
);

my %keyword = map { $_ => 1 } qw(
    False None True and as assert async await break class continue def del elif
    else except finally for from global if import in is lambda nonlocal not or
    pass raise return try while with yield __debug__
);

sub python_names {
    my ($names, @reserved) = @_;
    my %taken = (%keyword, map { $_ => 1 } @reserved);
    my %mapped;

    # Keep usable names before choosing replacements for the rest.
    for my $name (@$names) {
        next if $taken{$name} || $name =~ /\A__/;
        $mapped{$name} = $name;
        $taken{$name} = 1;
    }
    for my $name (@$names) {
        next if exists $mapped{$name};
        # A prefix avoids both Python's double-underscore name mangling and
        # the special behavior of magic methods.
        my $candidate = $name =~ /\A__/ ? "idl$name" : "${name}_";
        $candidate .= '_' while $taken{$candidate};
        $mapped{$name} = $candidate;
        $taken{$candidate} = 1;
    }
    return \%mapped;
}

sub render {
    my ($model) = @_;
    my @records = @{$model->{records}};
    my @methods = @{$model->{methods}};
    my @imports = ('Protocol');
    push @imports, 'TypedDict' if @records;
    my $names = python_names([$model->{name}, map { $_->{name} } @records],
        @imports, values %primitive_type);
    my $type = sub { $primitive_type{$_[0]} // $names->{$_[0]} };

    my @sections = ('from typing import ' . join(', ', @imports));
    for my $record (@records) {
        my $name = $names->{$record->{name}};
        my @fields = @{$record->{fields}};
        my %annotations = map { $type->($_->{type}) => 1 } @fields;
        if (grep { $keyword{$_->{name}} || $_->{name} =~ /\A__/
                || $annotations{$_->{name}} } @fields) {
            # Functional TypedDict preserves literal keys and keeps their
            # names out of scope when resolving the field types.
            my @items;
            for my $field (@fields) {
                my $annotation = $primitive_type{$field->{type}}
                    // qq("$names->{$field->{type}}");
                push @items, qq(        "$field->{name}": $annotation,);
            }
            push @sections, "$name = TypedDict(\n    \"$name\",\n    {\n"
                . join("\n", @items) . "\n    },\n)";
        } elsif (@fields) {
            push @sections, "class $name(TypedDict):\n" . join("\n", map {
                "    $_->{name}: " . $type->($_->{type})
            } @fields);
        } else {
            push @sections, "class $name(TypedDict): ...";
        }
    }

    my $interface = "class $names->{$model->{name}}(Protocol):";
    if (@methods) {
        my @annotations = map { $type->($_->{type}) }
            map { $_, @{$_->{args}} } @methods;
        my $method_names = python_names([map { $_->{name} } @methods],
            @annotations, qw(_abc_impl _is_protocol _is_runtime_protocol));
        my @signatures;
        for my $method (@methods) {
            my $args = python_names([map { $_->{name} } @{$method->{args}}], 'self');
            my $params = join(', ', 'self', map {
                "$args->{$_->{name}}: " . $type->($_->{type})
            } @{$method->{args}});
            push @signatures, "    def $method_names->{$method->{name}}($params) -> "
                . $type->($method->{type}) . ': ...';
        }
        push @sections, join("\n", $interface, @signatures);
    } else {
        push @sections, "$interface ...";
    }
    return join("\n\n", @sections) . "\n";
}

sub {
    my ($sdk) = @_;
    $sdk->register(generator => python => sub {
        my ($model) = @_;
        return {kind => 'python', data => render($model), marker => '#'};
    });
};
