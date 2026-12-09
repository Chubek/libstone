package aurocks

import "testing"

func TestCalc(t *testing.T) {
	p := &Parser{
		RuleAction: func(rule int, a []Value) Value {
			switch rule {
			case 1:
				return a[0] + a[2]
			case 2:
				return a[0] - a[2]
			case 4:
				return a[0] * a[2]
			case 5:
				if a[2] == 0 {
					return 0
				}
				return a[0] / a[2]
			case 9:
				return a[1]
			default:
				return a[0]
			}
		},
		LeafAction: func(term int, text []byte) Value {
			if term != 0 {
				return 0
			}
			var n Value
			for _, b := range text {
				n = n*10 + Value(b-'0')
			}
			return n
		},
	}
	cases := map[string]Value{"1+2*3": 7, "(1+2)*3": 9, "10/2-3": 2}
	for src, want := range cases {
		r := p.Parse([]byte(src))
		if !r.Ok || r.Value != want || r.Ambiguous {
			t.Fatalf("%s: ok=%v value=%d want=%d trees=%d err=%s",
				src, r.Ok, r.Value, want, r.Trees, r.Error)
		}
	}
}
