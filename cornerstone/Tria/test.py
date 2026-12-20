from dataclasses import dataclass
from typing import List, Literal
from tria import Parser

@dataclass
class Assignment:
    name: str
    operator: Literal["="]
    value: int | str

parser = Parser(Assignment)
assert parser.parse("answer=42") == Assignment("answer", "=", 42)
assert parser.parse("x=y") == Assignment("x", "=", "y")
print(parser.parse("offset=-12"))

@dataclass
class Row:
    comma: Literal[","]
    value: int

@dataclass
class Numbers:
    first: int
    rest: list[Row]
    end: Literal[";"] | None

nums = Parser(Numbers)
assert nums.parse("1,2,-3;") == Numbers(1, [Row(",", 2), Row(",", -3)], ";")
assert nums.parse("8") == Numbers(8, [], None)

@dataclass
class Group:
    left: Literal["("]
    contents: "int | Group"
    right: Literal[")"]

assert Parser(Group).parse("((9))").contents.contents == 9

@dataclass
class OrderedLists:
    numbers_first: list[int | Literal["1"]]
    comma: Literal[","]
    literals_first: list[Literal["1"] | int]

assert Parser(OrderedLists).parse("1,1") == OrderedLists([1], ",", ["1"])

for model in (List, list[int, str], Literal[()], Literal[1]):
    try:
        Parser(model)
    except TypeError:
        continue
    raise AssertionError(model)

for s in ["=1", "x=", "x=3!", "x=1\0"]:
    try:
        parser.parse(s)
    except ValueError:
        continue
    raise AssertionError(s)
