CXX = g++
CXXFLAGS = -m32 -std=c++20 -O2 -Wall -Wextra -Wno-volatile -ffreestanding -fno-exceptions -fno-rtti -fno-threadsafe-statics \
           -fno-stack-protector -fno-pic -fno-pie -mgeneral-regs-only -fno-asynchronous-unwind-tables -fno-tree-loop-distribute-patterns -MMD
ifeq ($(KEY),vidpid)
CXXFLAGS += -DORIGINAL_DESIGN_KEY
endif
SRC = $(shell find src -name '*.cpp') src/kernel/boot.S
OBJ = $(SRC:%=build/%.o)

build/driver.elf: $(OBJ) linker.ld
	$(CXX) -m32 -nostdlib -static -no-pie -Wl,--build-id=none -T linker.ld -o $@ $(OBJ) -lgcc
build/%.cpp.o: %.cpp Makefile
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -c $< -o $@
build/%.S.o: %.S
	@mkdir -p $(@D)
	$(CXX) -m32 -c $< -o $@
run: build/driver.elf
	python3 run.py
test: build/driver.elf
	python3 test/run_tests.py
clean:
	rm -rf build
.PHONY: run test clean
-include $(shell find build -name '*.d' 2>/dev/null)
