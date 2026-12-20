module Effects
resource File { ownership = linear destructor = close }
qualifier Owned(A : Type)
qualifier Borrowed(r : Region,A : Type)
effect IO {
    Read : Unit -> String
    Write : String -> Unit
}
effect Throw(E : Type) { Raise : E -> Never }
signature close : Owned(File) -> Unit
def release : Owned(File) -> Unit = lambda f : Owned(File) => close(f)
def greet : Unit -> Unit ! { IO } = lambda x : Unit => IO_Write("hello")
signature readFile : String -> String ! { IO,Throw(String) }
