.POSIX:
CC = cc
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic
all: libtria.a libtria.so demo tria_embed_example
tria.o: tria.c tria.h tria_embed.h
	$(CC) $(CFLAGS) -fPIC -c tria.c
libtria.a: tria.o
	ar rcs $@ tria.o
libtria.so: tria.o
	$(CC) -shared -o $@ tria.o
demo: examples/demo.c tria.h libtria.a
	$(CC) $(CFLAGS) -I. -o $@ examples/demo.c libtria.a
tria_embed_example: examples/embed.c tria_embed.h libtria.a
	$(CC) $(CFLAGS) -I. -o $@ examples/embed.c libtria.a
test: test.c libtria.a
	$(CC) $(CFLAGS) -o $@ test.c libtria.a
test_embed: test_embed.c tria_embed.h libtria.a
	$(CC) $(CFLAGS) -o $@ test_embed.c libtria.a
check: all test test_embed
	./test
	./test_embed
	./tria_embed_example
	./demo '12+(3+45)'
	./demo '12+(3+45)' examples/sum.tria
	./demo 'port=8080, mode=dev' examples/settings.tria
	python3 -B test.py
	PYTHONPATH=. python3 -B examples/coordinates.py '(12,-7)'
clean:
	rm -f demo tria_embed_example test test_embed tria.o libtria.a libtria.so
