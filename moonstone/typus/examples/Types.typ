module Types
primitive Int32 : Type { repr = signed bits = 32 align = 4 endian = native }
primitive UInt8 : Type
primitive UInt16 : Type
subtype UInt8 <: UInt16
primitive Producer(+A : Type) : Type
primitive Consumer(-A : Type) : Type
primitive Cell(=A : Type) : Type
newtype UserId = Int
opaque FileHandle : Type
alias Text = String
alias Coordinate = Float64 * Float64
kind Unary = Type -> Type
primitive Array : Unary
alias IntMap = lambda V : Type => Map(Int,V)
record Pair(A : Type,B : Type) { first : A second : B }
variant List(A : Type) { Nil Cons(A,List(A)) }
variant Option(A : Type) { None Some(A) }
variant Color { Red Green Blue RGB(UInt8,UInt8,UInt8) }
refine Range(lo : Int, hi : Int) = Int where lo <= self and self <= hi
alias Month = Range(1,12)
def january : Month = 1
def item : Option(Int) = Some(Int,5)
def person : Pair(String,Int) = MkPair(String,Int,"Ada",42)
class Eq(A : Type) { eq : A -> A -> Bool }
instance Eq(Int) { eq = lambda x : Int => lambda y : Int => x == y }
signature same : forall A : Type. requires Eq(A). A -> A -> Bool
def test : Bool = same(Int,2,2)
compute Select : Bool -> Type -> Type -> Type {
    Select(True,A,B) => A
    Select(False,A,B) => B
}
alias Number = Select(True,Int,Float64)
record Point2D { x : Int y : Int }
record Point3D extends Point2D { z : Int }
compute Sum : List(Int) -> Int {
    Sum(Nil(Int)) => 0
    Sum(Cons(Int,n,xs)) => n + Sum(xs)
}
compute BothTrue : Bool -> Bool -> Bool {
    BothTrue(False,b) => False
    BothTrue(True,False) => False
    BothTrue(True,True) => True
}
