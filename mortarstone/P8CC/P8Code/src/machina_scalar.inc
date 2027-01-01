R"machdl(
machine P8Scalar {
    stack = 1024;
    slots = 1024;
    memory = 1;

    instruction NOP() stack 0 -> 0 { next; }
    instruction PUSH(value:imm) stack 0 -> 1 { push(value); next; }
    instruction POP() stack 1 -> 0 { let ignored = pop(); next; }
    instruction DUP() stack 1 -> 2 { push(peek()); next; }
    instruction SWAP() stack 2 -> 2 {
        let b = pop(); let a = pop(); push(b); push(a); next;
    }
    instruction ROT() stack 3 -> 3 {
        let c = pop(); let b = pop(); let a = pop(); push(b); push(c); push(a); next;
    }
    instruction LOD(slot:slot) stack 0 -> 1 { push(load(slot)); next; }
    instruction STR(slot:slot) stack 1 -> 0 { store(slot, pop()); next; }
    instruction REPL(slot:slot) stack 1 -> 1 {
        let a = pop(); push(load(slot)); store(slot, a); next;
    }
    instruction P_LOD() stack 1 -> 1 { push(load(pop())); next; }
    instruction P_STR() stack 2 -> 0 { let value = pop(); store(pop(), value); next; }
    instruction P_REPL() stack 2 -> 1 {
        let value = pop(); let slot = pop(); push(load(slot)); store(slot, value); next;
    }

    instruction ADD(mask:imm, sign:imm, mode:imm) stack 2 -> 1 {
        let b = pop(); let a = pop(); let r = (a + b) & mask;
        let top = 0x8000000000000000;
        let overflow = (sign == 0 && (r ^ top) < (a ^ top)) ||
                       (sign != 0 && ((a ^ b) & sign) == 0 && ((a ^ r) & sign));
        if (mode != 1 && overflow) {
            require(mode == 2);
            if (a & sign) { push(sign); } else { push(mask ^ sign); }
        } else { push(r); }
        next;
    }
    instruction SUB(mask:imm, sign:imm, mode:imm) stack 2 -> 1 {
        let b = pop(); let a = pop(); let r = (a - b) & mask;
        let top = 0x8000000000000000;
        let overflow = (sign == 0 && (a ^ top) < (b ^ top)) ||
                       (sign != 0 && ((a ^ b) & sign) && ((a ^ r) & sign));
        if (mode != 1 && overflow) {
            require(mode == 2);
            if (sign == 0 || (a & sign)) { push(sign); } else { push(mask ^ sign); }
        } else { push(r); }
        next;
    }
    instruction MUL(mask:imm, sign:imm, mode:imm) stack 2 -> 1 {
        let b = pop(); let a = pop();
        let full = ((a ^ sign) - sign) * ((b ^ sign) - sign);
        let r = full & mask;
        if (mode != 1 && full != ((r ^ sign) - sign)) {
            require(mode == 2);
            if (sign != 0 && full < 0) { push(sign); } else { push(mask ^ sign); }
        } else { push(r); }
        next;
    }
    instruction NEGATE(mask:imm, sign:imm, mode:imm, absolute:imm) stack 1 -> 1 {
        let a = pop();
        if (absolute && !(a & sign)) { push(a); }
        else {
            if (mode != 1 && ((sign == 0 && a != 0) || (sign != 0 && a == sign))) {
                require(mode == 2);
                if (sign != 0) { push(mask ^ sign); } else { push(0); }
            } else { push(-a & mask); }
        }
        next;
    }
    instruction OFFSET(mask:imm, sign:imm, mode:imm, delta:imm) stack 1 -> 1 {
        let a = pop();
        let overflow = (delta == 1 && a == (mask ^ sign)) || (delta == -1 && a == sign);
        if (mode != 1 && overflow) {
            require(mode == 2);
            push(a);
        } else { push((a + delta) & mask); }
        next;
    }
    instruction DIVREM(mask:imm, sign:imm, remainder:imm) stack 2 -> 1 {
        let b = pop(); let a = pop();
        require(!(sign != 0 && a == sign && b == mask));
        let x = (a ^ sign) - sign; let y = (b ^ sign) - sign;
        if (remainder) { push((x % y) & mask); }
        else { push((x / y) & mask); }
        next;
    }
    instruction BAND() stack 2 -> 1 { let b = pop(); push(pop() & b); next; }
    instruction BOR() stack 2 -> 1 { let b = pop(); push(pop() | b); next; }
    instruction BXOR() stack 2 -> 1 { let b = pop(); push(pop() ^ b); next; }
    instruction BNOT(mask:imm) stack 1 -> 1 { push(~pop() & mask); next; }
    instruction SHL(mask:imm, width:imm) stack 2 -> 1 {
        let n = pop(); let a = pop();
        if (n >= width) { push(0); } else { push((a << n) & mask); }
        next;
    }
    instruction SHR(mask:imm, width:imm, sign:imm) stack 2 -> 1 {
        let n = pop(); let a = pop();
        if (n >= width) {
            if (a & sign) { push(mask); } else { push(0); }
        } else {
            if (sign) { push((((a ^ sign) - sign) >> n) & mask); }
            else {
                if (n == 0) { push(a); }
                else { push(((a >> 1) & 0x7fffffffffffffff) >> (n - 1)); }
            }
        }
        next;
    }
    instruction CMP(sign:imm, bias:imm, predicate:imm) stack 2 -> 1 {
        let b = pop(); let a = pop();
        let x = ((a ^ sign) - sign) ^ bias; let y = ((b ^ sign) - sign) ^ bias;
        push((predicate == 0 && x == y) || (predicate == 1 && x != y) ||
             (predicate == 2 && x < y)  || (predicate == 3 && x <= y) ||
             (predicate == 4 && x > y)  || (predicate == 5 && x >= y));
        next;
    }
    instruction CONV(from_sign:imm, to_mask:imm, to_sign:imm, mode:imm) stack 1 -> 1 {
        let a = pop(); let top = 0x8000000000000000;
        let bits = (a ^ from_sign) - from_sign;
        let negative = (a & from_sign) != 0;
        let below = negative && to_sign == 0;
        let magnitude = (bits ^ -negative) + negative;
        let limit = (to_mask ^ to_sign) + (negative && to_sign != 0);
        if (mode != 1 && (below || (magnitude ^ top) > (limit ^ top))) {
            require(mode == 2);
            if (negative) { push(to_sign); } else { push(limit); }
        } else { push(bits & to_mask); }
        next;
    }
    instruction CHK(sign:imm, bias:imm, low:imm, high:imm) stack 1 -> 1 {
        let a = (((peek() ^ sign) - sign) ^ bias);
        require(a >= (((low ^ sign) - sign) ^ bias) && a <= (((high ^ sign) - sign) ^ bias));
        next;
    }

    instruction UJP(target:target) stack 0 -> 0 { jump(target); }
    instruction FJP(no:target, yes:target) stack 1 -> 0 {
        if (pop() == 0) { jump(no); } else { jump(yes); }
    }
    instruction RETURN0() stack 0 -> 0 { halt(0); }
    instruction RETURN1() stack 1 -> 0 { halt(pop()); }
    instruction TRAP(detail:imm) stack 0 -> 0 { write(0, detail); trap; }
)machdl"
