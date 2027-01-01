.POSIX:
BUILD = build
CMAKE = cmake
FLAGS = -DCMAKE_BUILD_TYPE=Release
JOBS = 2
PREFIX = /usr/local
all:
	$(CMAKE) -S . -B $(BUILD) $(FLAGS)
	$(CMAKE) --build $(BUILD) --parallel $(JOBS)
check: all
	ctest --test-dir $(BUILD) --output-on-failure
install: all
	$(CMAKE) --install $(BUILD) --prefix $(PREFIX)
clean:
	$(CMAKE) --build $(BUILD) --target clean
