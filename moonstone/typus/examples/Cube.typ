module Cube
theory LambdaArrow {
    sort Star
    sort Box
    axiom Star : Box
    product (Star,Star) => Star
}
theory SystemF extends LambdaArrow {
    product (Box,Star) => Star
}
theory LambdaPi extends LambdaArrow {
    product (Star,Box) => Box
}
theory CoC extends SystemF {
    product (Star,Box) => Box
    product (Box,Box) => Box
    conversion { beta delta }
}
