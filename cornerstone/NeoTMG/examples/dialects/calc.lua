return [[{"namespace":"calc","operations":[
{"name":"calc.number","operands":[],"results":["f64"],"effects":["pure"],"lower_to":"arith.constant"},
{"name":"calc.times","operands":["f64","f64"],"results":["f64"],"effects":["may_trap"],"lower_to":"arith.fmul"},
{"name":"calc.finish","operands":["f64"],"results":[],"effects":["control"],"lower_to":"func.return"}]}]]
