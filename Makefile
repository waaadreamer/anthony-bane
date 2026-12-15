# Clean C++20 Build for STS2 v0.114.0 (Round-9.1 / E2E v3.1)
CXX ?= g++
UNAME_M := $(shell uname -m)
ifeq ($(UNAME_M),x86_64)
  ARCH_FLAGS := -march=native -mavx2 -mfma
else ifeq ($(UNAME_M),amd64)
  ARCH_FLAGS := -march=native -mavx2 -mfma
else
  ARCH_FLAGS :=
endif

UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Linux)
  SHARED_OPT := -fno-semantic-interposition
else
  SHARED_OPT :=
endif

BASE_FLAGS := -O3 -std=c++20 $(ARCH_FLAGS) $(SHARED_OPT) -funroll-loops -pthread -Icpp/include
SO_FLAGS   := $(BASE_FLAGS) -fPIC -shared

HEADERS := $(shell find cpp/include -name '*.hpp')

PYTHON ?= python3

.PHONY: all libs tests test test-py test-all clean

all: libs

libs: build/libsts2_env.so build/libsts2_coop_env.so build/libsts2_search.so build/libsts2_infer.so build/libsts2_mcts_live.so

build/libsts2_env.so: cpp/src/env_c_api.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(SO_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/libsts2_coop_env.so: cpp/src/coop_env_c_api.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(SO_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/libsts2_search.so: cpp/src/search_c_api.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(SO_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/libsts2_infer.so: cpp/src/infer_c_api.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(SO_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/libsts2_mcts_live.so: mod/native/src/live_sync_c_api.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(SO_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

tests: build/test_sim_audit build/test_env_and_pools build/test_env_unit build/test_search_unit build/test_mcts_v4 build/test_live_mod_mcts build/test_silent build/test_fool build/test_necrobinder build/test_regent build/test_defect build/test_wiki_audit_fixes build/test_events_v115 build/test_coop_2p

build/test_sim_audit: cpp/tests/test_sim_audit.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/test_env_and_pools: cpp/tests/test_env_and_pools.cpp cpp/src/env_c_api.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/test_env_unit: cpp/tests/test_env_unit.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/test_search_unit: cpp/tests/test_search_unit.cpp cpp/src/search_c_api.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/test_mcts_v4: cpp/tests/test_mcts_v4.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/test_live_mod_mcts: cpp/tests/test_live_mod_mcts.cpp build/libsts2_mcts_live.so $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -Lbuild -lsts2_mcts_live -Wl,-rpath,$(CURDIR)/build -o $@.tmp && mv -f $@.tmp $@

build/bench_cpu_int8_mcts: cpp/tests/bench_cpu_int8_mcts.cpp build/libsts2_mcts_live.so $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -Lbuild -lsts2_mcts_live -Wl,-rpath,$(CURDIR)/build -o $@.tmp && mv -f $@.tmp $@

build/test_silent: cpp/tests/test_silent.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/test_fool: cpp/tests/test_fool.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/test_necrobinder: cpp/tests/test_necrobinder.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/test_regent: cpp/tests/test_regent.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/test_defect: cpp/tests/test_defect.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/test_wiki_audit_fixes: cpp/tests/test_wiki_audit_fixes.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/test_events_v115: cpp/tests/test_events_v115.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

build/test_coop_2p: cpp/tests/test_coop_2p.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(BASE_FLAGS) $< -o $@.tmp && mv -f $@.tmp $@

test: tests
	./build/test_sim_audit
	./build/test_env_and_pools
	./build/test_env_unit
	./build/test_search_unit
	./build/test_mcts_v4
	./build/test_live_mod_mcts
	./build/test_silent
	./build/test_fool
	./build/test_necrobinder
	./build/test_regent
	./build/test_defect
	./build/test_wiki_audit_fixes
	./build/test_events_v115
	./build/test_coop_2p

test-py: libs tests
	$(PYTHON) tests/test_e2e_stack.py
	$(PYTHON) tests/test_native_infer.py
	$(PYTHON) tests/test_v4_stack.py
	$(PYTHON) tests/test_silent_e2e.py
	$(PYTHON) tests/test_fool_e2e.py
	$(PYTHON) tests/test_necrobinder_e2e.py
	$(PYTHON) tests/test_regent_e2e.py
	$(PYTHON) tests/test_defect_e2e.py
	$(PYTHON) tests/test_coop_2p_stack.py

test-all: test test-py

clean:
	rm -rf build
