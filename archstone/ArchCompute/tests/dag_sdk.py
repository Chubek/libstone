import gc
import sys
import threading
import weakref

from archcompute import ADD, U32, DagCancelledError, Engine, Options, Resource


SOURCE = """computeir 1
input a u32 3
let b add a a
let c add b a
output c
"""
RESOURCE = Resource("python.dag", "python.dag", "Python DAG provider", op_mask=1 << ADD)


def rejects(call, message, exception=RuntimeError):
    try:
        call()
    except exception as exc:
        assert message in str(exc), exc
    else:
        raise AssertionError(f"expected {exception.__name__}: {message}")


def pump_until_done(loop, job):
    while not job.done():
        loop.pump(block=True)


def provider_lifetime():
    class Adder:
        def __call__(self, typ, op, a, b):
            assert (typ, op) == (U32, ADD)
            return tuple(x + y for x, y in zip(a, b))

    with Engine(cpu=False) as engine, engine.dag_loop(workers=1) as loop:
        adder = Adder()
        retained = weakref.ref(adder)
        engine.register(RESOURCE, adder)
        del adder
        words = [3, 5, 7]
        with engine.submit_dag(loop, SOURCE, {"a": words}, Options(tile_words=2)) as job:
            engine.close()
            words[0] = 100
            gc.collect()
            assert retained() is not None
            assert not job.done()
            rejects(job.result, "not ready")
            rejects(loop.close, "pending work")
            loop.pump()
            pump_until_done(loop, job)
            loop.close()  # A ready job and its result can outlive the loop.
            result = job.result()
            assert result["outputs"] == {"c": (U32, (9, 15, 21))}
            assert len(result["samples"]) == len(result["plan"]) == 4
            rejects(job.result, "already consumed")
        gc.collect()
        assert retained() is None


def owner_thread(loop, job):
    failures = []

    def worker():
        try:
            for operation in (loop.pump, loop.close, job.done, job.result, job.close):
                rejects(operation, "owner thread required")
            lib = loop._engine.lib
            assert lib.ac_dag_loop_pump(loop._handle, 0) == -1
            assert b"owner thread required" in lib.ac_last_error()
            assert lib.ac_dag_job_poll(job._handle) == -1
            assert b"owner thread required" in lib.ac_last_error()
        except BaseException as exc:
            failures.append(exc)

    thread = threading.Thread(target=worker)
    thread.start()
    thread.join(timeout=3)
    assert not thread.is_alive() and not failures, failures


def cancellation_during_execution():
    started, resume = threading.Event(), threading.Event()
    calls = []

    def provider(typ, op, a, b):
        calls.append((typ, op))
        started.set()
        assert resume.wait(timeout=3)
        return tuple(x + y for x, y in zip(a, b))

    with Engine(cpu=False) as engine, engine.dag_loop(workers=1) as loop:
        engine.register(RESOURCE, provider)
        with engine.submit_dag(loop, SOURCE, {"a": (1, 2, 3)}) as job:
            owner_thread(loop, job)
            failures = []

            def cancel():
                try:
                    assert started.wait(timeout=3)
                    job.cancel()
                except BaseException as exc:
                    failures.append(exc)
                finally:
                    resume.set()

            canceller = threading.Thread(target=cancel)
            canceller.start()
            try:
                pump_until_done(loop, job)
            finally:
                canceller.join(timeout=3)
            assert not canceller.is_alive() and not failures, failures
            rejects(job.result, "cancelled", DagCancelledError)
            assert calls == [(U32, ADD)]


def provider_exception():
    class BrokenError(RuntimeError):
        def __str__(self):
            raise RuntimeError("error while formatting")

    def raise_error(*_):
        raise BrokenError

    with Engine(cpu=False) as engine, engine.dag_loop() as loop:
        engine.register(RESOURCE, raise_error)
        with engine.submit_dag(loop, SOURCE, {"a": (1, 2, 3)}) as job:
            pump_until_done(loop, job)
            rejects(job.result, "Python provider raised an exception")


if __name__ == "__main__":
    with Engine() as engine:
        assert engine.dag_available() == bool(int(sys.argv[1]))
        if not engine.dag_available():
            rejects(engine.dag_loop, "LibEvt DAG support is unavailable")
            assert engine.run(SOURCE, {"a": (1, 2, 3)})["outputs"]["c"] == (U32, (3, 6, 9))
            print("Python DAG capability reports unavailable; synchronous SDK works")
            sys.exit(0)
    provider_lifetime()
    cancellation_during_execution()
    provider_exception()
    print("Python DAG callback lifetime, results, owner thread, cancellation and exceptions passed")
