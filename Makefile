OBJS=$(patsubst %.cc, %.o, $(wildcard *.cc))
DEPS=$(patsubst %.cc, %.d, $(wildcard *.cc))
CXX=g++
CXXFLAGS=-Wall -O3 -std=c++11 -flto -pthread
LDLIBS=-lstdc++fs -lgit2 -ltinfo
TARGET=flocc
MANPAGE=$(TARGET).1
INSTALL_DIR ?= /usr/local/
BIN_DIR     ?= $(INSTALL_DIR)/bin/
MAN_DIR     ?= $(INSTALL_DIR)/man/
RELEASE=0.1

all: $(DEPS) $(TARGET) $(MANPAGE)

version.h: Makefile
	./gen-version-h.sh $(RELEASE)

-include $(DEPS)

$(TARGET): $(OBJS)
	$(CXX) -flto -pthread -o $@ $+ $(LDLIBS)

%.d: %.cc version.h
	g++ -MM -c $(CXXFLAGS) $< > $@

$(MANPAGE): flocc.pod
	pod2man -c "Development Tools" -n $(TARGET) -r "$(TARGET) version $(RELEASE)" $+ > $@

install: $(TARGET)
	install -D -s -m 755 $(TARGET) $(BIN_DIR)
	install -D -m 644 $(MANPAGE) $(MAN_DIR)/man1/

userinstall:
	install -m 755 $(TARGET) ~/bin/

clean:
	rm -f $(TARGET) $(OBJS) $(MANPAGE) $(DEPS)

.PHONY: check
check: all
	$(CXX) $(CXXFLAGS) -I. tests/counters.cc counters.o -o /tmp/flocc-counters-check
	/tmp/flocc-counters-check
	$(CXX) $(CXXFLAGS) -I. tests/pool.cc count_pool.o counting.o counters.o md4.o -o /tmp/flocc-pool-check
	/tmp/flocc-pool-check
	$(CXX) $(CXXFLAGS) -I. tests/pipeline.cc $(filter-out flocc.o,$(OBJS)) $(LDLIBS) -o /tmp/flocc-pipeline-check
	/tmp/flocc-pipeline-check
	CHECK_JOBS=1 python3 tests/check.py
	python3 tests/output.py
