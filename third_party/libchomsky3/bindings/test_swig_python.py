"""Integration tests for the generated Python module.

Set PYTHONPATH to the directory containing Chomsky3.py and _Chomsky3.
"""
import gc
import unittest

import Chomsky3


class BindingTests(unittest.TestCase):
    def test_parser_lifetime_and_results(self):
        parser = Chomsky3.Parser("abc")
        self.assertTrue(parser.matches("abc"))
        self.assertFalse(parser.matches("zzz"))
        self.assertTrue(parser.error_message())
        self.assertTrue(parser.matches("abc"))
        self.assertEqual(parser.error_message(), "")
        del parser
        gc.collect()

    def test_invalid_pattern(self):
        with self.assertRaises(ValueError):
            Chomsky3.Parser("[")

    def test_utf8_input(self):
        self.assertTrue(Chomsky3.Parser("é").matches("é"))

    def test_text_validation(self):
        parser = Chomsky3.Parser("abc")
        for value in (None, b"abc", 123):
            with self.subTest(value=value), self.assertRaises(TypeError):
                parser.matches(value)
            with self.subTest(value=value), self.assertRaises(TypeError):
                Chomsky3.Parser(value)
            with self.subTest(value=value), self.assertRaises(TypeError):
                Chomsky3.chomsky3_unicode_codepoint(value)
        for function in (parser.matches, Chomsky3.Parser,
                         Chomsky3.chomsky3_unicode_codepoint):
            with self.subTest(function=function), self.assertRaises(ValueError):
                function("a\0b")

    def test_unicode_and_version(self):
        self.assertEqual(Chomsky3.chomsky3_version(), "3.0.0")
        self.assertEqual(Chomsky3.chomsky3_unicode_name(65),
                         "LATIN CAPITAL LETTER A")
        self.assertEqual(Chomsky3.chomsky3_unicode_codepoint("SPACE"), 32)
        self.assertIsNone(Chomsky3.chomsky3_unicode_name(0x110000))
        self.assertEqual(Chomsky3.chomsky3_unicode_codepoint("not a name"),
                         0xFFFFFFFF)


if __name__ == "__main__":
    unittest.main()
