main: smark any(digit) scopy.one <x> smark any(digit) scopy.two eof = {
<module {> *
<  %a = calc.number() [> one <];> *
<  %b = calc.number() [> two <];> *
<  %c = calc.times(%a, %b);> *
<  calc.finish(%c);> *
<}> *
} emit;
digit: <<0123456789>>;
