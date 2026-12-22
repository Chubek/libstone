.POSIX:
CC = cc
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic
OBJECTS = tria.o tria_sdk.o tria_meta.o
all: libtria.a libtria.so demo tria_embed_example tria_evaluate_example tria_meta_example
tria.o: tria.c tria.h tria_embed.h
	$(CC) $(CFLAGS) -fPIC -c tria.c
tria_sdk.o: tria_sdk.c tria_sdk.h tria_embed.h tria.h
	$(CC) $(CFLAGS) -fPIC -c tria_sdk.c
tria_meta.o: tria_meta.c tria_meta.h tria_embed.h tria.h
	$(CC) $(CFLAGS) -fPIC -c tria_meta.c
libtria.a: $(OBJECTS)
	ar rcs $@ $(OBJECTS)
libtria.so: $(OBJECTS)
	$(CC) -shared -o $@ $(OBJECTS)
demo: examples/demo.c tria.h libtria.a
	$(CC) $(CFLAGS) -I. -o $@ examples/demo.c libtria.a
tria_embed_example: examples/embed.c tria_embed.h libtria.a
	$(CC) $(CFLAGS) -I. -o $@ examples/embed.c libtria.a
tria_evaluate_example: examples/evaluate.c tria_sdk.h libtria.a
	$(CC) $(CFLAGS) -I. -o $@ examples/evaluate.c libtria.a
tria_meta_example: examples/metagrammar.c tria_meta.h libtria.a
	$(CC) $(CFLAGS) -I. -o $@ examples/metagrammar.c libtria.a
test: test.c libtria.a
	$(CC) $(CFLAGS) -o $@ test.c libtria.a
test_embed: test_embed.c tria_embed.h libtria.a
	$(CC) $(CFLAGS) -o $@ test_embed.c libtria.a
test_sdk: test_sdk.c tria_sdk.h tria_meta.h libtria.a
	$(CC) $(CFLAGS) -o $@ test_sdk.c libtria.a
check: all test test_embed test_sdk
	./test
	./test_embed
	./test_sdk
	./tria_embed_example
	./demo '12+(3+45)'
	./demo '12+(3+45)' examples/sum.tria
	./demo 'port=8080, mode=dev' examples/settings.tria
	./demo '1h30m15s' examples/duration.tria
	./tria_evaluate_example '7+(12+3)'
	./tria_meta_example
	python3 -B test.py
	PYTHONPATH=. python3 -B examples/coordinates.py '(12,-7)'
clean:
	rm -f demo tria_embed_example tria_evaluate_example tria_meta_example \
	    test test_embed test_sdk $(OBJECTS) libtria.a libtria.so
