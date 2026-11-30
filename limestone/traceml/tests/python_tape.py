import unittest

import limestone as ls


class TraceTapeTest(unittest.TestCase):
    def test_round_trip(self):
        code = [
            (ls.LIMESTONE_TRACEML_TAPE_CONSTANT, -2, 0),
            (ls.LIMESTONE_TRACEML_TAPE_SUB, 0, 0),
            (ls.LIMESTONE_TRACEML_TAPE_PRINT, 0, 0),
            (ls.LIMESTONE_TRACEML_TAPE_STOP, 0, 0),
        ]
        with ls.TraceTape(code) as tape:
            self.assertEqual(tape.run([40, 40]), ((40,), 42, 4))
            data = tape.to_bytes()
        with self.assertRaises(ValueError):
            tape.run()
        self.assertEqual(data[:12], b"TMLT\x01\x00\x00\x00\x04\x00\x00\x00")
        with ls.TraceTape.from_bytes(data) as restored:
            self.assertEqual(restored.to_bytes(), data)
            self.assertEqual(restored.run((40,)), ((), 42, 4))
            with self.assertRaises(ls.LimestoneError) as error:
                restored.run((40,), step_limit=2)
            self.assertEqual(error.exception.code, ls.LIMESTONE_RESOURCE_LIMIT)

    def test_bad_inputs(self):
        with self.assertRaises(ls.LimestoneError) as error:
            ls.TraceTape.from_bytes(b"TMLT")
        self.assertEqual(error.exception.code, ls.LIMESTONE_PARSE)
        with self.assertRaises(ls.LimestoneError) as error:
            ls.TraceTape([(255, 0, 0)])
        self.assertEqual(error.exception.code, ls.LIMESTONE_UNSUPPORTED)
        with self.assertRaises(OverflowError):
            ls.TraceTape([(1 << 32, 0, 0)])
        with self.assertRaises(OverflowError):
            ls.TraceTape([(ls.LIMESTONE_TRACEML_TAPE_CONSTANT, 1 << 63, 0)])
        with self.assertRaises(TypeError):
            ls.TraceTape([(ls.LIMESTONE_TRACEML_TAPE_STOP, 0)])
        with ls.TraceTape([(ls.LIMESTONE_TRACEML_TAPE_STOP, 0, 0)]) as tape:
            with self.assertRaises(OverflowError):
                tape.run([-(1 << 63) - 1])


if __name__ == "__main__":
    unittest.main()
