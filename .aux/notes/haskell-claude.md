# Comprehensive Haskell Tutorial and Overview

## Table of Contents
1. [Introduction to Haskell](#introduction)
2. [Basic Syntax and Types](#basic-syntax)
3. [Functions and Function Application](#functions)
4. [Pattern Matching](#pattern-matching)
5. [Lists and List Comprehensions](#lists)
6. [Algebraic Data Types](#algebraic-data-types)
7. [Type Classes and Polymorphism](#type-classes)
8. [Monads and Functors](#monads-functors)
9. [Advanced Features](#advanced-features)
10. [Standard Library Overview](#standard-library)
11. [Toolset and Ecosystem](#toolset)
12. [Common Patterns and Idioms](#patterns-idioms)

---

## Introduction to Haskell {#introduction}

Haskell is a purely functional, statically typed, lazy programming language. Key characteristics:

- **Pure**: Functions have no side effects by default
- **Lazy**: Expressions are evaluated only when needed
- **Statically typed**: Types are checked at compile time
- **Type inference**: The compiler can deduce types automatically
- **Immutable**: Data structures cannot be modified after creation

### Philosophy and Design Principles

Haskell emphasizes:
- Mathematical elegance and correctness
- Compositionality (building complex programs from simple parts)
- Referential transparency (expressions can be replaced by their values)
- Strong type safety to prevent runtime errors

---

## Basic Syntax and Types {#basic-syntax}

### Comments

```haskell
-- Single line comment

{-
Multi-line comment
Can span multiple lines
-}
```

### Basic Types

```haskell
-- Integer types
x :: Int        -- Fixed-precision integer
y :: Integer    -- Arbitrary-precision integer

-- Floating point
pi :: Double
e :: Float

-- Characters and Strings
c :: Char
c = 'a'

s :: String    -- String is [Char]
s = "Hello"

-- Boolean
flag :: Bool
flag = True    -- or False

-- Unit type (similar to void)
unit :: ()
unit = ()
```

### Type Signatures

```haskell
-- Function type signatures
add :: Int -> Int -> Int
add x y = x + y

-- Polymorphic types (type variables start with lowercase)
identity :: a -> a
identity x = x

-- Constrained polymorphism
equality :: Eq a => a -> a -> Bool
equality x y = x == y
```

### Basic Operators

```haskell
-- Arithmetic
2 + 3        -- 5
10 - 4       -- 6
3 * 7        -- 21
15 / 3       -- 5.0 (floating division)
15 `div` 3   -- 5 (integer division)
15 `mod` 4   -- 3 (modulo)
2 ^ 3        -- 8 (exponentiation)

-- Comparison
5 == 5       -- True
5 /= 3       -- True (not equal)
5 > 3        -- True
5 <= 5       -- True

-- Logical
True && False  -- False (and)
True || False  -- True (or)
not True       -- False

-- Function composition
(.) :: (b -> c) -> (a -> b) -> a -> c
f . g = \x -> f (g x)

-- Function application
($) :: (a -> b) -> a -> b
f $ x = f x    -- Low precedence application
```

---

## Functions and Function Application {#functions}

### Function Definition

```haskell
-- Simple function
square :: Int -> Int
square x = x * x

-- Multiple parameters
add :: Int -> Int -> Int
add x y = x + y

-- Pattern matching in parameters
factorial :: Int -> Int
factorial 0 = 1
factorial n = n * factorial (n - 1)

-- Guards (conditional definitions)
abs' :: Int -> Int
abs' x
| x >= 0    = x
| otherwise = -x

-- Where clauses
quadratic :: Double -> Double -> Double -> Double -> Double
quadratic a b c x = a * x^2 + b * x + c
where
discriminant = b^2 - 4*a*c
```

### Higher-Order Functions

```haskell
-- Functions that take functions as parameters
map :: (a -> b) -> [a] -> [b]
map _ []     = []
map f (x:xs) = f x : map f xs

-- Example usage
squares = map square [1,2,3,4,5]  -- [1,4,9,16,25]

-- Filter function
filter :: (a -> Bool) -> [a] -> [a]
filter _ []     = []
filter p (x:xs)
| p x       = x : filter p xs
| otherwise = filter p xs

-- Folding (reduction)
foldr :: (a -> b -> b) -> b -> [a] -> b
foldr _ acc []     = acc
foldr f acc (x:xs) = f x (foldr f acc xs)

sum' :: [Int] -> Int
sum' = foldr (+) 0
```

### Lambda Functions

```haskell
-- Anonymous functions
(\x -> x + 1)    -- Lambda that adds 1

-- Usage with higher-order functions
squares = map (\x -> x * x) [1,2,3,4,5]

-- Multiple parameters
add' = \x y -> x + y

-- Partial application
add10 = add 10    -- Function that adds 10 to its argument
result = add10 5  -- 15
```

### Currying

```haskell
-- All functions in Haskell are curried by default
add :: Int -> Int -> Int    -- Actually Int -> (Int -> Int)
add x y = x + y

-- Partial application
increment = add 1
result = increment 5    -- 6

-- Point-free style
sum' :: [Int] -> Int
sum' = foldr (+) 0     -- No explicit parameter
```

---

## Pattern Matching {#pattern-matching}

### Basic Patterns

```haskell
-- Literal patterns
isZero :: Int -> Bool
isZero 0 = True
isZero _ = False    -- Wildcard pattern

-- Variable patterns
first :: (a, b) -> a
first (x, _) = x

-- Constructor patterns
data Color = Red | Green | Blue

colorName :: Color -> String
colorName Red   = "red"
colorName Green = "green"
colorName Blue  = "blue"
```

### List Patterns

```haskell
-- Empty list and cons patterns
listLength :: [a] -> Int
listLength []     = 0
listLength (_:xs) = 1 + listLength xs

-- Multiple elements
firstTwo :: [a] -> Maybe (a, a)
firstTwo (x:y:_) = Just (x, y)
firstTwo _       = Nothing

-- As-patterns (@)
duplicate :: [a] -> [a]
duplicate [] = []
duplicate all@(x:xs) = x : all    -- 'all' refers to the entire list
```

### Guards and Pattern Matching

```haskell
classify :: Int -> String
classify x
  | x < 0     = "negative"
  | x == 0    = "zero"
  | x < 10    = "small positive"
  | otherwise = "large positive"

-- Pattern guards
lookup' :: Eq a => a -> [(a, b)] -> Maybe b
lookup' _ [] = Nothing
lookup' key ((k, v) : rest)
| key == k  = Just v
| otherwise = lookup' key rest
```

### Case Expressions

```haskell
-- Case expressions for pattern matching
describeList :: [a] -> String
describeList xs = case xs of
  []      -> "empty"
  [x]     -> "singleton"
  [x, y]  -> "pair"
  _       -> "longer list"

-- Nested patterns
processData :: Either String Int -> String
processData input = case input of
  Left err    -> "Error: " ++ err
  Right value -> case value of
    0 -> "Zero"
    n | n > 0 -> "Positive: " ++ show n
    n         -> "Negative: " ++ show n
```

---

## Lists and List Comprehensions {#lists}

### List Basics

```haskell
-- List literal syntax
numbers = [1, 2, 3, 4, 5]
chars = ['a', 'b', 'c']
strings = ["hello", "world"]

-- Range syntax
oneToTen = [1..10]
evens = [2, 4..20]
infinite = [1..]    -- Infinite list (lazy evaluation)

-- List construction
cons = 1 : [2, 3, 4]    -- [1, 2, 3, 4]
empty = []

-- List concatenation
combined = [1, 2] ++ [3, 4]    -- [1, 2, 3, 4]
```

### List Functions

```haskell
-- Common list functions
head [1,2,3]     -- 1 (first element)
tail [1,2,3]     -- [2,3] (all but first)
last [1,2,3]     -- 3 (last element)
init [1,2,3]     -- [1,2] (all but last)
length [1,2,3]   -- 3
null []          -- True
reverse [1,2,3]  -- [3,2,1]

-- Safe versions
safeHead :: [a] -> Maybe a
safeHead []    = Nothing
safeHead (x:_) = Just x

-- List indexing (0-based)
(!!) :: [a] -> Int -> a
[1,2,3] !! 1    -- 2

-- Taking and dropping
take 3 [1,2,3,4,5]    -- [1,2,3]
drop 2 [1,2,3,4,5]    -- [3,4,5]
splitAt 2 [1,2,3,4,5] -- ([1,2], [3,4,5])
```

### List Comprehensions

```haskell
-- Basic comprehension
squares = [x^2 | x <- [1..10]]    -- [1,4,9,16,25,36,49,64,81,100]

-- With predicates
evens = [x | x <- [1..20], even x]    -- [2,4,6,8,10,12,14,16,18,20]

-- Multiple generators
pairs = [(x,y) | x <- [1,2,3], y <- [1,2,3]]
-- [(1,1),(1,2),(1,3),(2,1),(2,2),(2,3),(3,1),(3,2),(3,3)]

-- With multiple conditions
pythagorean = [(x,y,z) | x <- [1..10], 
                         y <- [x..10], 
                         z <- [y..10], 
                         x^2 + y^2 == z^2]

-- String manipulation (strings are lists)
removeVowels = [c | c <- "Hello World", c `notElem` "aeiouAEIOU"]
-- "Hll Wrld"

-- Nested comprehensions
matrix = [[x*y | y <- [1..3]] | x <- [1..3]]
-- [[1,2,3],[2,4,6],[3,6,9]]
```

---

## Algebraic Data Types {#algebraic-data-types}

### Sum Types (Unions)

```haskell
-- Simple enumeration
data Color = Red | Green | Blue
  deriving (Show, Eq)

-- Sum types with data
data Shape = Circle Double 
           | Rectangle Double Double 
           | Triangle Double Double Double
  deriving (Show, Eq)

-- Using sum types
area :: Shape -> Double
area (Circle r) = pi * r^2
area (Rectangle w h) = w * h
area (Triangle a b c) = 
  let s = (a + b + c) / 2
  in sqrt (s * (s - a) * (s - b) * (s - c))
```

### Product Types (Records)

```haskell
-- Traditional syntax
data Person = Person String Int String    -- name, age, email
  deriving (Show, Eq)

-- Record syntax
data PersonRec = PersonRec {
  name :: String,
  age :: Int,
  email :: String
} deriving (Show, Eq)

-- Using records
john = PersonRec { name = "John", age = 30, email = "john@example.com" }

-- Accessing fields
johnName = name john
johnAge = age john

-- Updating records
olderJohn = john { age = 31 }
```

### Recursive Data Types

```haskell
-- Binary tree
data Tree a = Empty | Node a (Tree a) (Tree a)
  deriving (Show, Eq)

-- Tree operations
insert :: Ord a => a -> Tree a -> Tree a
insert x Empty = Node x Empty Empty
insert x (Node y left right)
  | x <= y    = Node y (insert x left) right
  | otherwise = Node y left (insert x right)

-- Linked list (equivalent to built-in list)
data List a = Nil | Cons a (List a)
  deriving (Show, Eq)

-- Natural numbers
data Nat = Zero | Succ Nat
  deriving (Show, Eq)

toInt :: Nat -> Int
toInt Zero = 0
toInt (Succ n) = 1 + toInt n
```

### Parameterized Types

```haskell
-- Maybe type (built-in)
data Maybe a = Nothing | Just a
  deriving (Show, Eq)

-- Either type for error handling
data Either a b = Left a | Right b
  deriving (Show, Eq)

-- Custom parameterized type
data Pair a b = Pair a b
  deriving (Show, Eq)

-- Usage examples
safeDivision :: Double -> Double -> Maybe Double
safeDivision _ 0 = Nothing
safeDivision x y = Just (x / y)

parseInteger :: String -> Either String Int
parseInteger str = 
  case reads str of
    [(n, "")] -> Right n
    _         -> Left ("Cannot parse: " ++ str)
```

### Newtypes

```haskell
-- Newtype for wrapping existing types
newtype UserId = UserId Int
  deriving (Show, Eq)

newtype Email = Email String
  deriving (Show, Eq)

-- Zero runtime cost wrapper
createUser :: UserId -> Email -> String -> String
createUser (UserId uid) (Email email) name = 
  "User " ++ name ++ " (ID: " ++ show uid ++ ", Email: " ++ email ++ ")"
```

---

## Type Classes and Polymorphism {#type-classes}

### Built-in Type Classes

```haskell
-- Eq: equality testing
class Eq a where
  (==) :: a -> a -> Bool
  (/=) :: a -> a -> Bool
  x /= y = not (x == y)
  x == y = not (x /= y)

-- Ord: ordering
class Eq a => Ord a where
  compare :: a -> a -> Ordering
  (<), (<=), (>), (>=) :: a -> a -> Bool
  max, min :: a -> a -> a

-- Show: string representation
class Show a where
  show :: a -> String

-- Read: parsing from string
class Read a where
  read :: String -> a
```

### Custom Type Class Instances

```haskell
data Color = Red | Green | Blue

-- Manual instance
instance Eq Color where
  Red == Red = True
  Green == Green = True
  Blue == Blue = True
  _ == _ = False

instance Show Color where
  show Red = "Red"
  show Green = "Green"
  show Blue = "Blue"

-- Or use deriving
data Color' = Red' | Green' | Blue'
  deriving (Eq, Show, Ord)
```

### Custom Type Classes

```haskell
-- Define a type class for serializable types
class Serializable a where
  serialize :: a -> String
  deserialize :: String -> Maybe a

-- Instance for Int
instance Serializable Int where
  serialize = show
  deserialize s = case reads s of
    [(n, "")] -> Just n
    _         -> Nothing

-- Instance for lists
instance Serializable a => Serializable [a] where
  serialize xs = "[" ++ intercalate "," (map serialize xs) ++ "]"
  deserialize = undefined  -- Simplified

-- Type class with multiple parameters
class Convertible a b where
  convert :: a -> b

instance Convertible Int String where
  convert = show

instance Convertible String Int where
  convert s = case reads s of
    [(n, "")] -> n
    _         -> error "Cannot convert"
```

### Functor, Applicative, and Monad

```haskell
-- Functor: types that can be mapped over
class Functor f where
  fmap :: (a -> b) -> f a -> f b

instance Functor Maybe where
  fmap _ Nothing = Nothing
  fmap f (Just x) = Just (f x)

instance Functor [] where
  fmap = map

-- Applicative: functors with application
class Functor f => Applicative f where
  pure :: a -> f a
  (<*>) :: f (a -> b) -> f a -> f b

instance Applicative Maybe where
  pure = Just
  Nothing <*> _ = Nothing
  (Just f) <*> something = fmap f something

-- Monad: composable computations
class Applicative m => Monad m where
  (>>=) :: m a -> (a -> m b) -> m b
  return :: a -> m a
  return = pure

instance Monad Maybe where
  Nothing >>= _ = Nothing
  (Just x) >>= f = f x
```

---

## Monads and Functors {#monads-functors}

### Understanding Functors

```haskell
-- Functor laws:
-- 1. fmap id = id
-- 2. fmap (f . g) = fmap f . fmap g

-- Examples with different functors
examples :: IO ()
examples = do
  -- Maybe functor
  let maybeValue = Just 5
  print $ fmap (+1) maybeValue    -- Just 6
  print $ fmap (+1) Nothing       -- Nothing
  
  -- List functor
  let numbers = [1, 2, 3]
  print $ fmap (*2) numbers       -- [2, 4, 6]
  
  -- Function functor
  let addOne = (+1)
  let timesTwoThenAddOne = fmap addOne (*2)
  print $ timesTwoThenAddOne 5    -- 11 (5*2+1)
```

### Applicative Functors

```haskell
-- Applicative allows applying functions inside contexts
applicativeExamples :: IO ()
applicativeExamples = do
  -- Maybe applicative
  let maybeAdd = Just (+)
  let result1 = maybeAdd <*> Just 3 <*> Just 5    -- Just 8
  print result1
  
  -- With pure
  let result2 = pure (+) <*> Just 3 <*> Just 5    -- Just 8
  print result2
  
  -- Using <$> (infix fmap)
  let result3 = (+) <$> Just 3 <*> Just 5         -- Just 8
  print result3
  
  -- List applicative (cartesian product)
  let functions = [(+1), (*2)]
  let values = [1, 2, 3]
  print $ functions <*> values    -- [2,3,4,2,4,6]

-- Validation with Applicative
data User = User String Int String    -- name, age, email

validateUser :: String -> String -> String -> Either [String] User
validateUser name ageStr email =
  User <$> validateName name
       <*> validateAge ageStr
       <*> validateEmail email
  where
    validateName n
      | length n > 0 = Right n
      | otherwise = Left ["Name cannot be empty"]
    
    validateAge a = case reads a of
      [(age, "")] | age > 0 -> Right age
      _ -> Left ["Invalid age"]
    
    validateEmail e
      | '@' `elem` e = Right e
      | otherwise = Left ["Invalid email"]
```

### Monads in Detail

```haskell
-- Maybe Monad for chained computations
safeDivision :: Double -> Double -> Maybe Double
safeDivision _ 0 = Nothing
safeDivision x y = Just (x / y)

safeSqrt :: Double -> Maybe Double
safeSqrt x
  | x >= 0 = Just (sqrt x)
  | otherwise = Nothing

-- Chaining with >>=
computation :: Double -> Double -> Maybe Double
computation x y = do
  result1 <- safeDivision x y
  result2 <- safeSqrt result1
  return (result2 * 2)

-- Equivalent without do notation
computation' :: Double -> Double -> Maybe Double
computation' x y = 
  safeDivision x y >>= \result1 ->
  safeSqrt result1 >>= \result2 ->
  return (result2 * 2)

-- List Monad for non-deterministic computation
pairs :: [Int] -> [Int] -> [(Int, Int)]
pairs xs ys = do
  x <- xs
  y <- ys
  return (x, y)

-- List monad with filtering
pythagoreanTriples :: Int -> [(Int, Int, Int)]
pythagoreanTriples n = do
  x <- [1..n]
  y <- [x..n]
  z <- [y..n]
  guard (x^2 + y^2 == z^2)
  return (x, y, z)
```

### IO Monad

```haskell
-- Basic IO operations
basicIO :: IO ()
basicIO = do
  putStrLn "What's your name?"
  name <- getLine
  putStrLn $ "Hello, " ++ name

-- File operations
fileOperations :: IO ()
fileOperations = do
  content <- readFile "input.txt"
  let processedContent = map toUpper content
  writeFile "output.txt" processedContent
  putStrLn "File processed successfully"

-- Error handling in IO
safeFileRead :: FilePath -> IO (Either IOError String)
safeFileRead path = do
  result <- try (readFile path)
  case result of
    Left err -> return (Left err)
    Right content -> return (Right content)
```

### Custom Monads

```haskell
-- State Monad (simplified version)
newtype State s a = State { runState :: s -> (a, s) }

instance Functor (State s) where
  fmap f (State run) = State $ \s ->
    let (a, s') = run s
    in (f a, s')

instance Applicative (State s) where
  pure a = State $ \s -> (a, s)
  (State f) <*> (State x) = State $ \s ->
    let (fab, s') = f s
        (a, s'') = x s'
    in (fab a, s'')

instance Monad (State s) where
  (State run) >>= f = State $ \s ->
    let (a, s') = run s
        (State run') = f a
    in run' s'

-- State operations
get :: State s s
get = State $ \s -> (s, s)

put :: s -> State s ()
put s = State $ \_ -> ((), s)

-- Example using State monad
type Counter = State Int

increment :: Counter ()
increment = do
  count <- get
  put (count + 1)

decrement :: Counter ()
decrement = do
  count <- get
  put (count - 1)

-- Running state computations
counterExample :: Counter Int
counterExample = do
  increment
  increment
  decrement
  get

result = runState counterExample 0    -- (1, 1)
```

---

## Advanced Features {#advanced-features}

### Lazy Evaluation

```haskell
-- Infinite data structures
fibonacci :: [Integer]
fibonacci = 0 : 1 : zipWith (+) fibonacci (tail fibonacci)

-- Take first 10 Fibonacci numbers
first10Fib = take 10 fibonacci

-- Lazy evaluation allows efficient programming
-- Only computes what's needed
lazyExample :: [Int]
lazyExample = take 5 [x^2 | x <- [1..]]    -- Only computes first 5 squares

-- Strictness control
strictSum :: [Int] -> Int
strictSum = foldl' (+) 0    -- Strict left fold

-- seq forces evaluation
forceEval :: Int -> Int -> Int
forceEval x y = x `seq` (x + y)
```

### Type System Extensions

```haskell
{-# LANGUAGE GADTs #-}
{-# LANGUAGE DataKinds #-}
{-# LANGUAGE KindSignatures #-}
{-# LANGUAGE TypeFamilies #-}

-- Generalized Algebraic Data Types (GADTs)
data Expr a where
  IntLit :: Int -> Expr Int
  BoolLit :: Bool -> Expr Bool
  Add :: Expr Int -> Expr Int -> Expr Int
  Eq :: Eq a => Expr a -> Expr a -> Expr Bool

eval :: Expr a -> a
eval (IntLit n) = n
eval (BoolLit b) = b
eval (Add x y) = eval x + eval y
eval (Eq x y) = eval x == eval y

-- Type families
type family F a where
  F Int = String
  F Bool = [Int]
  F [a] = Maybe a

-- Phantom types
data Tagged tag a = Tagged a

newtype UserId = UserId Int
newtype ProductId = ProductId Int

taggedUser :: Tagged UserId String
taggedUser = Tagged "John"

taggedProduct :: Tagged ProductId String
taggedProduct = Tagged "Laptop"
```

### Higher-Kinded Types

```haskell
-- Types that take type parameters
class Functor f where
  fmap :: (a -> b) -> f a -> f b

-- f has kind * -> *
-- Maybe, [], IO are all of kind * -> *

-- Higher-kinded polymorphism
class Functor f => Applicative f where
  pure :: a -> f a
  (<*>) :: f (a -> b) -> f a -> f b

-- Natural transformations
type (~>) f g = forall a. f a -> g a

maybeToList :: Maybe ~> []
maybeToList Nothing = []
maybeToList (Just x) = [x]
```

### Multi-Parameter Type Classes

```haskell
{-# LANGUAGE MultiParamTypeClasses #-}
{-# LANGUAGE FunctionalDependencies #-}

class Convertible a b | a -> b where
  convert :: a -> b

instance Convertible String Int where
  convert = read

instance Convertible Int String where
  convert = show

-- Functional dependencies: a determines b
-- For any type a, there's only one type b it can convert to
```

### Template Haskell

```haskell
{-# LANGUAGE TemplateHaskell #-}

import Language.Haskell.TH

-- Generate simple functions at compile time
makeLenses ''PersonRec    -- Generates lens functions

-- Custom Template Haskell
genShow :: Name -> Q [Dec]
genShow name = do
  info <- reify name
  case info of
    TyConI (DataD _ _ _ _ constructors _) ->
      [d| instance Show $(conT name) where
            show = $(generateShowImpl constructors)
        |]
    _ -> fail "Can only derive Show for data types"
```

---

## Standard Library Overview {#standard-library}

### Prelude (Automatically Imported)

```haskell
-- Basic functions available by default
-- Already covered: map, filter, foldr, etc.

-- Useful Prelude functions
zip :: [a] -> [b] -> [(a, b)]
zip [1,2,3] ['a','b','c']    -- [(1,'a'),(2,'b'),(3,'c')]

zipWith :: (a -> b -> c) -> [a] -> [b] -> [c]
zipWith (+) [1,2,3] [4,5,6]  -- [5,7,9]

iterate :: (a -> a) -> a -> [a]
iterate (*2) 1    -- [1,2,4,8,16,32,...]

until :: (a -> Bool) -> (a -> a) -> a -> a
until (>100) (*2) 1    -- 128

-- Maybe utilities
maybe :: b -> (a -> b) -> Maybe a -> b
maybe 0 (+1) (Just 5)    -- 6
maybe 0 (+1) Nothing     -- 0

-- Either utilities
either :: (a -> c) -> (b -> c) -> Either a b -> c
either show (*2) (Left "error")     -- "error"
either show (*2) (Right 5)          -- 10
```

### Data.List

```haskell
import Data.List

-- Sorting and searching
sort [3,1,4,1,5]         -- [1,1,3,4,5]
sortBy compare [3,1,4]   -- [1,3,4]
nub [1,2,2,3,3,3]       -- [1,2,3] (remove duplicates)

-- Grouping and partitioning
group [1,1,2,3,3,3]      -- [[1,1],[2],[3,3,3]]
groupBy (==) "aabbcc"    -- ["aa","bb","cc"]

partition even [1,2,3,4,5,6]  -- ([2,4,6], [1,3,5])

-- String operations
intercalate ", " ["apple", "banana", "cherry"]  -- "apple, banana, cherry"
intersperse ',' "hello"                         -- "h,e,l,l,o"

-- Subsequences
isPrefixOf "hello" "hello world"    -- True
isSuffixOf "world" "hello world"    -- True
isInfixOf "low" "hello world"       -- True

-- Finding elements
find even [1,3,5,6,7]    -- Just 6
elemIndex 'l' "hello"    -- Just 2
elemIndices 'l' "hello"  -- [2,3]

-- List transformations
transpose [[1,2,3], [4,5,6]]    -- [[1,4], [2,5], [3,6]]
```

### Data.Map

```haskell
import qualified Data.Map as Map

-- Creating maps
emptyMap = Map.empty
singletonMap = Map.singleton "key" 42
fromList = Map.fromList [("apple", 5), ("banana", 3), ("cherry", 8)]

-- Querying maps
value = Map.lookup "apple" fromList    -- Just 5
exists = Map.member "apple" fromList   -- True
size = Map.size fromList               -- 3

-- Modifying maps
inserted = Map.insert "date" 12 fromList
updated = Map.update (\x -> Just (x + 1)) "apple" fromList
deleted = Map.delete "banana" fromList

-- Map operations
keys = Map.keys fromList        -- ["apple", "banana", "cherry"]
values = Map.elems fromList     -- [5, 3, 8]
assocs = Map.toList fromList    -- [("apple", 5), ("banana", 3), ("cherry", 8)]

-- Mapping over values
doubled = Map.map (*2) fromList
filtered = Map.filter (>5) fromList
```

### Data.Set

```haskell
import qualified Data.Set as Set

-- Creating sets
emptySet = Set.empty
singletonSet = Set.singleton 42
fromList = Set.fromList [1, 2, 3, 2, 1]    -- {1, 2, 3}

-- Set operations
union = Set.union (Set.fromList [1,2,3]) (Set.fromList [3,4,5])     -- {1,2,3,4,5}
intersection = Set.intersection (Set.fromList [1,2,3]) (Set.fromList [2,3,4])  -- {2,3}
difference = Set.difference (Set.fromList [1,2,3]) (Set.fromList [2,3,4])      -- {1}

-- Querying sets
member = Set.member 2 fromList      -- True
size = Set.size fromList            -- 3
toList = Set.toList fromList        -- [1,2,3]

-- Filtering and mapping
filtered = Set.filter even (Set.fromList [1,2,3,4,5,6])  -- {2,4,6}
mapped = Set.map (*2) (Set.fromList [1,2,3])             -- {2,4,6}
```

### Control.Monad

```haskell
import Control.Monad

-- Monadic combinators
sequence_ [putStrLn "Hello", putStrLn "World"]    -- Execute actions, ignore results

mapM_ :: Monad m => (a -> m b) -> [a] -> m ()
mapM_ print [1,2,3]    -- Print each number

replicateM :: Monad m => Int -> m a -> m [a]
replicateM 3 getLine   -- Read 3 lines

-- Conditional execution
when :: Monad m => Bool -> m () -> m ()
when (5 > 3) (putStrLn "5 is greater than 3")

unless :: Monad m => Bool -> m () -> m ()
unless (5 < 3) (putStrLn "5 is not less than 3")

-- Filtering in monads
filterM :: Monad m => (a -> m Bool) -> [a] -> m [a]
filterM (\x -> return (even x)) [1,2,3,4,5]    -- [2,4]

-- Forever and guard
forever :: Monad m => m a -> m b
-- forever (putStrLn "Hello")    -- Infinite loop

guard :: MonadPlus m => Bool -> m ()
example = do
  x <- [1,2,3,4,5]
  guard (even x)
  return (x * 2)    -- [4,8,20]
```

---

## Toolset and Ecosystem {#toolset}

### Build Tools and Package Managers

#### Stack

```bash
# Install Stack (Haskell Tool Stack)
curl -sSL https://get.haskellstack.org/ | sh

# Create new project
stack new myproject
cd myproject

# Build project
stack build

# Run executable
stack exec myproject-exe

# Install dependencies
stack install lens

# Start REPL with project loaded
stack ghci
```

**stack.yaml example:**
```yaml
resolver: lts-18.28
packages:
- .

extra-deps:
- some-package-1.0.0

flags: {}
extra-package-dbs: []
```

**package.yaml example:**
```yaml
name: myproject
version: 0.1.0.0
github: "user/myproject"
license: BSD3
author: "Your Name"
maintainer: "your.email@example.com"

dependencies:
- base >= 4.7 && < 5
- containers
- text
- bytestring

executables:
  myproject-exe:
    main: Main.hs
    source-dirs: app
    ghc-options:
    - -threaded
    - -rtsopts
    - -with-rtsopts=-N

library:
  source-dirs: src
  exposed-modules:
  - MyLib

tests:
  myproject-test:
    main: Spec.hs
    source-dirs: test
    dependencies:
    - myproject
    - hspec
```

#### Cabal

```bash
# Initialize new project
cabal init

# Build project
cabal build

# Run project
cabal run

# Install package globally
cabal install package-name

# Start REPL
cabal repl
```

**myproject.cabal example:**
```cabal
cabal-version: 2.2
name: myproject
version: 0.1.0.0
synopsis: A short one-line description
description: A longer description
license: BSD-3-Clause
author: Your Name
maintainer: your.email@example.com

common common-options
  default-language: Haskell2010
  ghc-options:
    -Wall
    -Wcompat
    -Widentities
    -Wincomplete-uni-patterns
    -Wincomplete-record-updates

library
  import: common-options
  exposed-modules: MyLib
  build-depends:
    base >=4.14 && <5,
    containers,
    text
  hs-source-dirs: src

executable myproject
  import: common-options
  main-is: Main.hs
  build-depends:
    base,
    myproject
  hs-source-dirs: app

test-suite myproject-test
  import: common-options
  type: exitcode-stdio-1.0
  main-is: Spec.hs
  build-depends:
    base,
    myproject,
    hspec
  hs-source-dirs: test
```

### Testing Frameworks

#### HSpec

```haskell
-- test/Spec.hs
import Test.Hspec
import MyLib

main :: IO ()
main = hspec $ do
  describe "Math operations" $ do
    it "adds two numbers correctly" $ do
      add 2 3 `shouldBe` 5
    
    it "handles zero addition" $ do
      add 0 5 `shouldBe` 5
      add 5 0 `shouldBe` 5
    
    it "multiplies correctly" $ do
      multiply 3 4 `shouldBe` 12

  describe "List operations" $ do
    it "reverses a list" $ do
      reverse [1,2,3] `shouldBe` [3,2,1]
    
    it "handles empty list" $ do
      reverse ([] :: [Int]) `shouldBe` []

-- Property-based testing with QuickCheck
import Test.QuickCheck

prop_reverseReverse :: [Int] -> Bool
prop_reverseReverse xs = reverse (reverse xs) == xs

prop_addCommutative :: Int -> Int -> Bool
prop_addCommutative x y = add x y == add y x

-- Integration with HSpec
describe "Properties" $ do
  it "reverse is involutive" $ property prop_reverseReverse
  it "addition is commutative" $ property prop_addCommutative
```

#### QuickCheck (Property Testing)

```haskell
import Test.QuickCheck

-- Basic property
prop_sort_length :: [Int] -> Bool
prop_sort_length xs = length (sort xs) == length xs

-- Conditional properties
prop_insert_sorted :: Int -> [Int] -> Property
prop_insert_sorted x xs = 
  isSorted xs ==> isSorted (insert x xs)
  where
    isSorted [] = True
    isSorted [_] = True
    isSorted (a:b:rest) = a <= b && isSorted (b:rest)

-- Custom generators
genPositiveInt :: Gen Int
genPositiveInt = choose (1, 100)

genNonEmptyList :: Gen [Int]
genNonEmptyList = listOf1 arbitrary

-- Using custom generators
prop_with_custom_gen :: Property
prop_with_custom_gen = 
  forAll genPositiveInt $ \n ->
  forAll genNonEmptyList $ \xs ->
    length xs > 0 && n > 0

-- Running tests
main = do
  quickCheck prop_sort_length
  quickCheck prop_insert_sorted
  quickCheck prop_with_custom_gen
```

### Linters and Static Analysis

#### HLint

```bash
# Install HLint
stack install hlint
# or
cabal install hlint

# Run on single file
hlint MyModule.hs

# Run on entire project
hlint src/

# Generate report
hlint src/ --report=report.html
```

**HLint suggestions example:**
```haskell
-- Original code
f xs = map (\x -> x + 1) xs

-- HLint suggests
f = map (+1)

-- Original
if condition then True else False

-- HLint suggests
condition

-- Original
case xs of
  [] -> 0
  _  -> length xs

-- HLint suggests
length xs
```

#### Stan (Static Analysis)

```bash
# Install Stan
stack install stan

# Run analysis
stan check

# Configuration file: .stan.toml
[check]
  # Enable/disable specific inspections
  inspection = ["redundant-constraint", "unused-type-variable"]
```

### Formatters

#### Ormolu

```bash
# Install Ormolu
stack install ormolu

# Format single file
ormolu --mode inplace MyModule.hs

# Check if file needs formatting
ormolu --mode check MyModule.hs

# Format entire project
find . -name "*.hs" -exec ormolu --mode inplace {} \;
```

#### Brittany

```bash
# Install Brittany
stack install brittany

# Format file
brittany --write-mode inplace MyModule.hs

# Configuration file: brittany.yaml
conf_layout:
  lconfig_indentAmount: 2
  lconfig_cols: 80
```

### Parser Combinators

#### Parsec

```haskell
import Text.Parsec
import Text.Parsec.String (Parser)

-- Basic parsers
digit :: Parser Char
digit = oneOf "0123456789"

integer :: Parser Int
integer = read <$> many1 digit

-- Parsing expressions
data Expr = Num Int | Add Expr Expr | Mul Expr Expr
  deriving (Show)

number :: Parser Expr
number = Num <$> integer

factor :: Parser Expr
factor = number <|> (char '(' *> expr <* char ')')

term :: Parser Expr
term = chainl1 factor (Mul <$ char '*')

expr :: Parser Expr
expr = chainl1 term (Add <$ char '+')

-- Usage
parseExpr :: String -> Either ParseError Expr
parseExpr = parse expr ""

-- Example: parseExpr "2+3*4" -- Right (Add (Num 2) (Mul (Num 3) (Num 4)))
```

#### Megaparsec

```haskell
import Text.Megaparsec
import Text.Megaparsec.Char
import qualified Text.Megaparsec.Char.Lexer as L
import Data.Void

type Parser = Parsec Void String

-- Lexer with whitespace handling
sc :: Parser ()
sc = L.space space1 lineCmnt blockCmnt
  where
    lineCmnt  = L.skipLineComment "//"
    blockCmnt = L.skipBlockComment "/*" "*/"

lexeme :: Parser a -> Parser a
lexeme = L.lexeme sc

symbol :: String -> Parser String
symbol = L.symbol sc

-- Number parser
integer :: Parser Integer
integer = lexeme L.decimal

-- Expression parser with error recovery
pExpr :: Parser Expr
pExpr = makeExprParser pTerm operatorTable

operatorTable :: [[Operator Parser Expr]]
operatorTable =
  [ [ InfixL (Mul <$ symbol "*")
    , InfixL (Div <$ symbol "/")
    ]
  , [ InfixL (Add <$ symbol "+")
    , InfixL (Sub <$ symbol "-")
    ]
  ]
```

### Useful Libraries

#### Text Processing

```haskell
import qualified Data.Text as T
import qualified Data.Text.IO as TIO

-- Text (more efficient than String for large text)
processText :: T.Text -> T.Text
processText = T.toUpper . T.filter (/= ' ')

-- Reading and writing files
main = do
  content <- TIO.readFile "input.txt"
  let processed = processText content
  TIO.writeFile "output.txt" processed
```

#### ByteString

```haskell
import qualified Data.ByteString as BS
import qualified Data.ByteString.Lazy as LBS
import qualified Data.ByteString.Char8 as BC

-- Binary data processing
readBinaryFile :: FilePath -> IO BS.ByteString
readBinaryFile = BS.readFile

-- Network/HTTP often uses ByteString
import Network.HTTP.Simple

fetchData :: IO LBS.ByteString
fetchData = do
  response <- httpLBS "http://httpbin.org/get"
  return $ getResponseBody response
```

#### Aeson (JSON)

```haskell
{-# LANGUAGE DeriveGeneric #-}
import Data.Aeson
import GHC.Generics

data Person = Person
  { name :: String
  , age :: Int
  , email :: String
  } deriving (Generic, Show)

instance ToJSON Person
instance FromJSON Person

-- Encoding to JSON
person = Person "John" 30 "john@example.com"
jsonString = encode person

-- Decoding from JSON
decodePerson :: LBS.ByteString -> Maybe Person
decodePerson = decode

-- Custom JSON instances
instance ToJSON Person where
  toJSON (Person n a e) = object
    [ "name" .= n
    , "age" .= a
    , "email" .= e
    ]

instance FromJSON Person where
  parseJSON = withObject "Person" $ \v -> Person
    <$> v .: "name"
    <*> v .: "age"
    <*> v .: "email"
```

#### STM (Software Transactional Memory)

```haskell
import Control.Concurrent.STM
import Control.Concurrent.Async

-- Thread-safe banking example
type Account = TVar Int

transfer :: Account -> Account -> Int -> STM ()
transfer from to amount = do
  fromBalance <- readTVar from
  toBalance <- readTVar to
  check (fromBalance >= amount)  -- Retry if insufficient funds
  writeTVar from (fromBalance - amount)
  writeTVar to (toBalance + amount)

-- Usage
main = do
  account1 <- newTVarIO 1000
  account2 <- newTVarIO 500
  
  -- Concurrent transfers
  async1 <- async $ atomically $ transfer account1 account2 100
  async2 <- async $ atomically $ transfer account2 account1 50
  
  wait async1
  wait async2
  
  balance1 <- readTVarIO account1
  balance2 <- readTVarIO account2
  putStrLn $ "Account 1: " ++ show balance1
  putStrLn $ "Account 2: " ++ show balance2
```

---

## Common Patterns and Idioms {#patterns-idioms}

### Point-Free Style

```haskell
-- With explicit parameters
sum' xs = foldl (+) 0 xs

-- Point-free style (no explicit parameters)
sum' = foldl (+) 0

-- Function composition
processData xs = reverse (sort (filter even xs))

-- Point-free with composition
processData = reverse . sort . filter even

-- More complex example
averageLength :: [String] -> Double
averageLength words = 
  let lengths = map length words
      total = sum lengths
      count = length words
  in fromIntegral total / fromIntegral count

-- Point-free version
averageLength = (/) <$> (fromIntegral . sum . map length) <*> (fromIntegral . length)
```

### Lens Pattern

```haskell
{-# LANGUAGE TemplateHaskell #-}
import Control.Lens

data Person = Person
  { _name :: String
  , _age :: Int
  , _address :: Address
  } deriving (Show)

data Address = Address
  { _street :: String
  , _city :: String
  } deriving (Show)

-- Generate lenses
makeLenses ''Person
makeLenses ''Address

-- Usage
john = Person "John" 30 (Address "123 Main St" "Springfield")

-- Getting values
johnName = john ^. name                    -- "John"
johnCity = john ^. address . city          -- "Springfield"

-- Setting values
olderJohn = john & age .~ 31               -- Set age to 31
movedJohn = john & address . city .~ "New York"  -- Change city

-- Modifying values
incrementAge = john & age %~ (+1)          -- Increment age

-- Multiple modifications
updatedJohn = john 
  & name .~ "John Doe"
  & age %~ (+1)
  & address . city .~ "Boston"
```

### Reader Pattern

```haskell
import Control.Monad.Reader

-- Configuration type
data Config = Config
  { dbUrl :: String
  , apiKey :: String
  , debugMode :: Bool
  }

type App = Reader Config

-- Functions that need configuration
connectDB :: App String
connectDB = do
  url <- asks dbUrl
  return $ "Connected to " ++ url

makeAPICall :: String -> App String
makeAPICall endpoint = do
  key <- asks apiKey
  debug <- asks debugMode
  let result = "API call to " ++ endpoint ++ " with key " ++ key
  return $ if debug then result ++ " (debug)" else result

-- Composing operations
appLogic :: App String
appLogic = do
  dbStatus <- connectDB
  apiResult <- makeAPICall "/users"
  return $ dbStatus ++ ", " ++ apiResult

-- Running the application
main = do
  let config = Config "postgresql://..." "secret-key" True
  let result = runReader appLogic config
  putStrLn result
```

### State Pattern

```haskell
import Control.Monad.State

-- Random number generator using State
type RNG = State Int

-- Linear congruential generator
nextRandom :: RNG Int
nextRandom = do
  seed <- get
  let newSeed = (seed * 1103515245 + 12345) `mod` (2^31)
  put newSeed
  return newSeed

-- Generate list of random numbers
randomList :: Int -> RNG [Int]
randomList n = replicateM n nextRandom

-- Stateful computation
gameState :: RNG (Int, [Int])
gameState = do
  score <- nextRandom
  numbers <- randomList 5
  return (score, numbers)

-- Running stateful computation
main = do
  let (result, finalSeed) = runState gameState 42
  putStrLn $ "Result: " ++ show result
  putStrLn $ "Final seed: " ++ show finalSeed
```

### Error Handling Patterns

```haskell
-- Using Either for error handling
data UserError = UserNotFound | InvalidEmail | DatabaseError String
  deriving (Show)

type UserResult a = Either UserError a

validateEmail :: String -> UserResult String
validateEmail email
  | '@' `elem` email = Right email
  | otherwise = Left InvalidEmail

findUser :: String -> UserResult User
findUser email = do
  validEmail <- validateEmail email
  -- Simulate database lookup
  if email == "john@example.com"
    then Right (User "John" validEmail)
    else Left UserNotFound

-- ExceptT for error handling in IO
import Control.Monad.Except

type App = ExceptT UserError IO

findUserIO :: String -> App User
findUserIO email = do
  validEmail <- liftEither $ validateEmail email
  result <- liftIO $ databaseLookup validEmail
  case result of
    Nothing -> throwError UserNotFound
    Just user -> return user

-- Running ExceptT
main = do
  result <- runExceptT (findUserIO "john@example.com")
  case result of
    Left err -> putStrLn $ "Error: " ++ show err
    Right user -> putStrLn $ "Found: " ++ show user
```

### Resource Management Pattern

```haskell
import Control.Exception (bracket)

-- Safe resource handling
withFile :: FilePath -> IOMode -> (Handle -> IO a) -> IO a
withFile path mode action = bracket
  (openFile path mode)    -- Acquire
  hClose                  -- Release
  action                  -- Use

-- Usage
processFile :: FilePath -> IO ()
processFile path = withFile path ReadMode $ \handle -> do
  contents <- hGetContents handle
  putStrLn $ "File has " ++ show (length (lines contents)) ++ " lines"

-- ResourceT for complex resource management
import Control.Monad.Trans.Resource

complexOperation :: IO ()
complexOperation = runResourceT $ do
  (_, handle1) <- allocate (openFile "file1.txt" ReadMode) hClose
  (_, handle2) <- allocate (openFile "file2.txt" WriteMode) hClose
  
  content <- liftIO $ hGetContents handle1
  liftIO $ hPutStr handle2 (map toUpper content)
  -- Resources automatically cleaned up
```

### Typeclass Pattern for Configuration

```haskell
class Monad m => MonadConfig m where
  getConfig :: m Config
  
class Monad m => MonadLogger m where
  logInfo :: String -> m ()
  logError :: String -> m ()

-- App monad that implements both
newtype App a = App (ReaderT Config IO a)
  deriving (Functor, Applicative, Monad, MonadIO)

instance MonadConfig App where
  getConfig = App ask

instance MonadLogger App where
  logInfo msg = liftIO $ putStrLn $ "[INFO] " ++ msg
  logError msg = liftIO $ putStrLn $ "[ERROR] " ++ msg

-- Functions constrained by capabilities
businessLogic :: (MonadConfig m, MonadLogger m, MonadIO m) => m ()
businessLogic = do
  config <- getConfig
  logInfo "Starting business logic"
  when (debugMode config) $ logInfo "Debug mode enabled"
  -- ... business logic
  logInfo "Business logic completed"
```

### Phantom Types for Type Safety

```haskell
-- State machine with phantom types
data Locked
data Unlocked

data Door state = Door String    -- Door name with phantom type

-- Smart constructors
lockDoor :: Door Unlocked -> Door Locked
lockDoor (Door name) = Door name

unlockDoor :: Door Locked -> Door Unlocked  
unlockDoor (Door name) = Door name

-- Only unlocked doors can be opened
openDoor :: Door Unlocked -> IO ()
openDoor (Door name) = putStrLn $ "Opening " ++ name

-- Compile-time safety
safeDoorExample :: IO ()
safeDoorExample = do
  let door = Door "Front Door" :: Door Locked
  let unlockedDoor = unlockDoor door
  openDoor unlockedDoor    -- This compiles
  -- openDoor door         -- This would not compile!
```

This comprehensive tutorial covers the fundamental and advanced aspects of Haskell. The language's powerful type system, functional programming paradigms, and rich ecosystem make it excellent for building robust, maintainable software. Practice with small examples and gradually work up to more complex projects to master these concepts.