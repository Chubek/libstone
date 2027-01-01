#!/usr/bin/env python3
"""Exercise real generated binaries and independently replay their evidence."""
import hashlib
import pathlib
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
yass = pathlib.Path(sys.argv[1]).resolve()

def run(*args, ok=True, stdout=None):
    result = subprocess.run([str(x) for x in args], cwd=root,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            text=True, timeout=180)
    if ok:
        assert result.returncode == 0, (args, result.stderr, result.stdout)
    else:
        assert result.returncode != 0, (args, result.stdout)
    if stdout is not None:
        assert result.stdout == stdout, (args, result.stdout)
    return result

def hashes(out):
    for line in (out / 'SHA256SUMS').read_text().splitlines():
        digest, name = line.split('  ', 1)
        assert hashlib.sha256((out / name).read_bytes()).hexdigest() == digest

with tempfile.TemporaryDirectory(prefix='yass-check-') as tmp:
    tmp = pathlib.Path(tmp)
    generator = tmp / 'cli generator'
    run(yass, 'generate', root/'profiles/CLIUtilGen.yass', generator)
    hashes(generator)
    assert (generator/'plan.hgp').read_bytes().startswith(b'HGP1;')
    assert (generator/'target.archdb.json').is_file()
    gen = generator/'CLIUtilGen'
    run(yass, 'generate', root/'profiles/CLIUtilGen.yass', generator, ok=False)
    for name, operation in [('xor8', lambda a,b:a^b), ('add8', lambda a,b:(a+b)&255),
                            ('mask8', lambda a,b:a&b)]:
        out = tmp/name
        spec = root/'examples'/f'{name}.util'
        run(gen, 'synthesize', spec, out)
        hashes(out)
        assert (out/'evidence.hge').read_bytes().startswith(b'HGE1;')
        assert (out/'candidate.fsp').read_bytes().startswith(b'FSP1;')
        run(gen, 'replay', spec, out)
        for a,b in [(0,0),(255,255),(128,17),(14,56)]:
            run(out/name, a, b, stdout=f'{operation(a,b)}\n')
        for bad in ['256','-1','abc','', '99999999999999999999999999']:
            run(out/name,bad,'1',ok=False)
        run(out/name,'--help')
        run(out/name,'1',ok=False)
        # Replaying a changed emitter output must fail.
        before=(out/'utility.c').read_bytes()
        (out/'utility.c').write_bytes(before+b'\n/* changed */\n')
        run(gen,'replay',spec,out,ok=False)
        (out/'utility.c').write_bytes(before)
        evidence=(out/'evidence.hge').read_bytes()
        (out/'evidence.hge').write_bytes(evidence[:-1]+b'!')
        run(gen,'replay',spec,out,ok=False)
        (out/'evidence.hge').write_bytes(evidence)
    # Example-only search has a deliberately bounded proof scope.
    examples_only=tmp/'examples-only.util'
    examples_only.write_text('utility password\nexample 2 3 2\nexample 4 9 4\nend\n')
    output=tmp/'examples-only'
    run(gen,'synthesize',examples_only,output)
    run(output/'password',19,21,stdout='19\n')
    run(gen,'replay',examples_only,output)
    # A 32-bit modular boundary: UINT32_MAX + 1 wraps to zero.
    wide_profile=tmp/'wide.yass'
    wide_profile.write_text('synthesizer WideGen\ndomain cli_word\nwidth 32\narity 2\nheight 2\nlimit 100\narch portable\noperator add\nconstant 0\nend\n')
    wide=tmp/'wide'
    run(yass,'generate',wide_profile,wide)
    wide_spec=tmp/'wide.util'; wide_spec.write_text('utility wideadd\nexample 4294967295 1 0\nexample 2147483648 2147483648 0\nexample 7 11 18\ncontract x0 x1 add\nend\n')
    wide_out=tmp/'wide-out'
    run(wide/'WideGen','synthesize',wide_spec,wide_out)
    run(wide_out/'wideadd',4294967295,4294967295,stdout='4294967294\n')
    run(wide/'WideGen','replay',wide_spec,wide_out)
    # Unsigned shifts agree with SMT bitvector semantics beyond the word width.
    shift_profile=tmp/'shift.yass'
    shift_profile.write_text(wide_profile.read_text().replace('WideGen', 'ShiftGen')
                             .replace('operator add', 'operator shl\noperator lshr'))
    shift_gen=tmp/'shift-gen'
    run(yass,'generate',shift_profile,shift_gen)
    for operation, example, result in [('shl', '3 2 12', '0\n'),
                                       ('lshr', '2147483648 31 1', '1\n')]:
        shift_spec=tmp/f'{operation}.util'
        shift_spec.write_text(f'utility shift\nexample {example}\n'
                              f'contract x0 x1 {operation}\nend\n')
        shift_out=tmp/operation
        run(shift_gen/'ShiftGen','synthesize',shift_spec,shift_out)
        run(shift_out/'shift',2147483648,31,stdout=result)
        for count in (32,64,4294967295):
            run(shift_out/'shift',4294967295,count,stdout='0\n')
        run(shift_gen/'ShiftGen','replay',shift_spec,shift_out)
    # A second generator with a different signature and grammar.
    unary=tmp/'unary'
    run(yass,'generate',root/'profiles/UnaryGen.yass',unary)
    out=tmp/'complement'
    run(unary/'UnaryGen','synthesize',root/'examples/complement.util',out)
    run(out/'complement',32768,stdout='32767\n')
    run(unary/'UnaryGen','replay',root/'examples/complement.util',out)
    # Generic joint synthesizer: protocol encoding and decoding are jointly
    # synthesized, with a grammar frozen independently of the dynamic query.
    protocol=tmp/'protocol-gen'
    run(yass,'generate',root/'profiles/ProtocolGen.yass',protocol)
    joint=tmp/'protocol-proof'
    spec=root/'examples/protocol.sl'
    run(protocol/'ProtocolGen','synthesize',spec,joint)
    hashes(joint)
    assert 'encode:' in (joint/'candidate.txt').read_text()
    assert 'decode:' in (joint/'candidate.txt').read_text()
    run(protocol/'ProtocolGen','replay',spec,joint)
    # Same frozen grammar, genuinely different constraint and solution.
    identity=tmp/'identity.sl'
    identity.write_text(spec.read_text().replace('(encode x) (not x)', '(encode x) x'))
    identity_out=tmp/'identity-proof'
    run(protocol/'ProtocolGen','synthesize',identity,identity_out)
    run(protocol/'ProtocolGen','replay',identity,identity_out)
    assert (identity_out/'candidate.txt').read_text()!=(joint/'candidate.txt').read_text()
    run(protocol/'ProtocolGen','replay',identity,joint,ok=False)
    impossible=tmp/'vacuous.sl'
    impossible.write_text(spec.read_text().replace('(check-synth)', '(assume false)\n(check-synth)'))
    run(protocol/'ProtocolGen','synthesize',impossible,tmp/'vacuous-out',ok=False)
    assert not (tmp/'vacuous-out').exists()
    changed=tmp/'changed.sl'
    changed.write_text(spec.read_text().replace('(a false (not B))','(a true (not B))'))
    run(protocol/'ProtocolGen','synthesize',changed,tmp/'changed-out',ok=False)
    assert not (tmp/'changed-out').exists()
    changed.write_bytes(spec.read_bytes() + b'; hidden byte \0\n')
    run(protocol/'ProtocolGen','synthesize',changed,tmp/'changed-out',ok=False)
    assert not (tmp/'changed-out').exists()
    # Contradictory semantic constraints, unsupported domain, trailing tokens,
    # missing fields, wrong arity, and bounded failure publish no artifacts.
    bad=tmp/'bad.util'
    for text in ['utility bad\nexample 1 2 3\nexample 1 2 4\nend\n',
                 'utility bad\nexample 1 2 4\ncontract x0 x1 add\nend\n',
                 'utility bad\nexample 1 2\nend\n',
                 'utility bad\nexample 1 2 3\nend\ntrailing\n',
                 'utility bad\nexample 1 2 3\ncontract add\nend\n',
                 'utility bad\nexample 0 0 99\nend\n']:
        bad.write_text(text)
        run(gen,'synthesize',bad,tmp/'bad-out',ok=False)
        assert not (tmp/'bad-out').exists()
    p=tmp/'bad.yass'; original=(root/'profiles/CLIUtilGen.yass').read_text()
    for data in [original.replace('cli_word','rtos'),original.replace('width 8','width 99'),
                 original.replace('operator xor','operator bogus'),original.replace('limit 1000','limit 1'),
                 original.replace('synthesizer CLIUtilGen','synthesizer Makefile'),
                 original+'trash\n']:
        p.write_text(data)
        run(yass,'generate',p,tmp/'bad-plan',ok=False)
        assert not (tmp/'bad-plan').exists()
print('YASS end-to-end generation, CLI execution, proof replay and rejection tests passed')
