BUILD_TYPE ?= Release

.PHONY: all configure clean

all: configure
	+cmake --build build

configure:
	cmake -S . -B build -DCMAKE_BUILD_TYPE="$(BUILD_TYPE)"

clean:
	@if test -f build/CMakeCache.txt; then cmake --build build --target clean; fi

.PHONY: figures
figures:
	python3 -B src/analysis/coverage_miyabi.py
	python3 -B src/analysis/generate_figures.py $(if $(EXPERIMENT),--experiment "$(EXPERIMENT)") $(if $(GAME),--game "$(GAME)")
