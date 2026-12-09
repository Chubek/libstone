"""Driver for the Python profile's generated calculator parser."""
import sys
import calc


def rule(r, a):
    if r == 1:
        return a[0] + a[2]
    if r == 2:
        return a[0] - a[2]
    if r == 4:
        return a[0] * a[2]
    if r == 5:
        return 0 if a[2] == 0 else a[0] // a[2]
    if r == 9:
        return a[1]
    return a[0]


def leaf(term, text):
    if term == 0:
        return int(text)
    return 0


def main():
    text = sys.argv[1] if len(sys.argv) > 1 else "1+2*3"
    parser = calc.Parser(rule, leaf)
    result = parser.parse(text)
    if not result.ok:
        print("error: " + result.error)
        return 1
    print(result.value)
    print("trees=%d ambiguous=%s profile=%s" %
          (result.trees, "true" if result.ambiguous else "false",
           calc.Parser.profile()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
