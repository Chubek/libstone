"""The backend includes only referenced imports and helpers in generated code."""
import base64
import bisect
import calendar
import collections
import csv
import datetime
import difflib
import fnmatch
import html
import io
from pathlib import PurePosixPath
import posixpath
import shlex
import textwrap
import unicodedata
import urllib.parse


def vectorPairs(left, right):
    if len(left) != len(right):
        raise ValueError("vectors must have equal length")
    return zip(left, right)


def nonnegative(value):
    if value < 0:
        raise ValueError("expected a nonnegative integer")
    return value


def nonnegativePower(base, exponent):
    return base ** nonnegative(exponent)


def byteVector(values):
    if any(x < 0 or x > 255 for x in values):
        raise ValueError("byte outside 0..255")
    return bytes(values)


def asObject(value):
    if not isinstance(value, dict):
        raise TypeError("expected a JSON object")
    return value


def asArray(value):
    if not isinstance(value, list):
        raise TypeError("expected a JSON array")
    return value


def tableRows(value):
    rows = asArray(value)
    for row in rows:
        if len(asArray(row)) != len(rows[0]):
            raise ValueError("table must be rectangular")
    return rows


def writeTable(value, delimiter):
    buf = io.StringIO(newline="")
    csv.writer(buf, delimiter=delimiter).writerows(tableRows(value))
    return buf.getvalue()


def selectKeys(value, keys):
    obj = asObject(value)
    return {k: obj[k] for k in keys}
