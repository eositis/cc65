# fork-816 unit tests: assembler encodings and compiler shape goldens for
# the 65816 fork.  Standalone; needs bin/cc65 and bin/ca65 built first:
#   make -C ../../src && make test
PY ?= python3

.PHONY: test clean

test:
	$(PY) runtests.py

clean:
	rm -rf out
