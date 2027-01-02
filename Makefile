CC := mwcceppc.exe
AS := mwasmeppc.exe

COMMIT_HASH := $(shell git rev-parse --short HEAD)
GAMESOURCE := ./GameSource
PULSAR := ./PulsarEngine
SECURE := ./rr-secure
SECURE_EXISTS := $(shell test -f "$(SECURE)/anticheat.txt" && echo 1)
SECURE_INCLUDE := $(if $(SECURE_EXISTS),-i $(SECURE),)
SECURE_EXTERNALS := $(if $(SECURE_EXISTS),-externals=$(SECURE)/anticheat.txt,)
KAMEK := Kamek.exe
KAMEK_H := ./KamekInclude
KAMEK_LOADER := ./Loader

ifneq ($(filter install%,$(MAKECMDGOALS)),)
PULSAR_RANDOM_KEY := $(shell python -c "import random; print(hex(random.randint(0, 0xFFFFFFFF)))")
$(info [PULSAR] Random Room Key generated: $(PULSAR_RANDOM_KEY))
else
PULSAR_RANDOM_KEY := 0xADD2BFAF
endif

# See https://stackoverflow.com/questions/51727566/
VERSION_FILE := PulsarEngine/Version.cpp

$(shell \
	printf "#include \"Version.hpp\"\n\nwchar_t *GIT_COMMIT = L\"%s\";\n" "$$(git describe --always --dirty --match 'NOT A TAG')" > $(VERSION_FILE).tmp; \
	if diff -q $(VERSION_FILE).tmp $(VERSION_FILE) >/dev/null 2>&1; then \
		rm $(VERSION_FILE).tmp; \
	else \
		mv $(VERSION_FILE).tmp $(VERSION_FILE); \
	fi \
)

-include .env

CFLAGS := -I- -i $(KAMEK_H) -i $(GAMESOURCE) $(SECURE_INCLUDE) -i $(PULSAR) -i $(KAMEK_LOADER) \
		  -opt all -inline auto -enum int -proc gekko -fp hard -sdata 0 -sdata2 0 -maxerrors 1 \
		  -func_align 4 -DPULSAR_RANDOM_KEY=$(PULSAR_RANDOM_KEY) $(CFLAGS)
ASFLAGS := -proc gekko -c

EXTERNALS := -externals=$(GAMESOURCE)/symbols.txt -externals=$(GAMESOURCE)/anticheat.txt $(SECURE_EXTERNALS) -versions=$(GAMESOURCE)/versions.txt

# Source files
CPP_SRCS := $(shell find $(PULSAR) -type f -name "*.cpp")
ASM_SRCS := $(shell find $(PULSAR) -type f -name "*.S")
SECURE_CPP_SRCS := $(if $(SECURE_EXISTS),$(shell find $(SECURE) -type f -name "*.cpp"),)
SECURE_ASM_SRCS := $(if $(SECURE_EXISTS),$(shell find $(SECURE) -type f -name "*.S"),)
PULSAR_CPP_SRCS := $(filter-out $(foreach src,$(SECURE_CPP_SRCS),$(PULSAR)/$(patsubst $(SECURE)/%,%,$(src))),$(CPP_SRCS))
PULSAR_ASM_SRCS := $(filter-out $(foreach src,$(SECURE_ASM_SRCS),$(PULSAR)/$(patsubst $(SECURE)/%,%,$(src))),$(ASM_SRCS))

# Object files
CPP_OBJS := $(patsubst $(PULSAR)/%.cpp, build/PulsarEngine/%.o, $(PULSAR_CPP_SRCS))
ASM_OBJS := $(patsubst $(PULSAR)/%.S, build/PulsarEngine/%.o, $(PULSAR_ASM_SRCS))
SECURE_CPP_OBJS := $(patsubst $(SECURE)/%.cpp, build/secure/%.o, $(SECURE_CPP_SRCS))
SECURE_ASM_OBJS := $(patsubst $(SECURE)/%.S, build/secure/%.o, $(SECURE_ASM_SRCS))

OBJS := $(CPP_OBJS) $(ASM_OBJS) $(SECURE_CPP_OBJS) $(SECURE_ASM_OBJS)

all: build force_link

.PHONY: all force_link clean test

test:
	@echo "CPP sources:"
	@echo "$(CPP_SRCS)"
	@echo "ASM sources:"
	@echo "$(ASM_SRCS)"

build:
	@mkdir -p build/PulsarEngine

build/kamek.o: $(KAMEK_H)/kamek.cpp | build
	@$(CC) $(CFLAGS) -c -o $@ $<

# C++ compilation
build/Worldwide.inc: WWConfig.pul CompConfig.pul PulsarPackCreator/WorldwideConfig.cs scripts/Worldwide/Program.cs scripts/Worldwide/Worldwide.csproj | build
	dotnet run --project scripts/Worldwide -- $< CompConfig.pul $@

build/PulsarEngine/Network/Worldwide.o: CFLAGS += -i build
build/PulsarEngine/Network/Worldwide.o: build/Worldwide.inc

build/PulsarEngine/%.o: $(PULSAR)/%.cpp | build
	@echo Compiling C++ $<...
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c -o $@ $<

# Assembly compilation (.S)
build/PulsarEngine/%.o: $(PULSAR)/%.S | build
	@echo Assembling $<...
	@mkdir -p $(dir $@)
	@$(AS) $(ASFLAGS) -o $@ $<

# External security sources
ifneq ($(SECURE_EXISTS),)
build/secure/DolphinRelease.hpp: $(SECURE)/Security/DolphinRelease.py .force | build
	@python $< $@

build/secure/Security/AntiCheat.o: CFLAGS += -i build/secure
build/secure/Security/AntiCheat.o: build/secure/DolphinRelease.hpp
endif

build/secure/%.o: $(SECURE)/%.cpp | build
	@echo Compiling Secure C++ $<...
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c -o $@ $<

build/secure/%.o: $(SECURE)/%.S | build
	@echo Assembling Secure $<...
	@mkdir -p $(dir $@)
	@$(AS) $(ASFLAGS) -o $@ $<

build/Network/RoomKey.o: .force

.force:

force_link: build/kamek.o $(OBJS)
	@echo Linking...
	@$(KAMEK) $^ -dynamic $(EXTERNALS) '-output-kamek=build/Code.$$KV$$.bin' -output-map=build/Code.map
	python scripts/combine_bin.py --versions $(GAMESOURCE)/versions.txt -p build/Code.P.bin \
		-e build/Code.E.bin -j build/Code.J.bin -o build/Code.pul

install: force_link
	@echo Copying binaries to $(RIIVO)/Binaries...
	@mkdir -p $(RIIVO)/Binaries
	@cp build/Code.pul $(RIIVO)/Binaries

clean:
	@echo Cleaning...
	@rm -rf build


LOADER_CPP_SRCS := $(shell find $(KAMEK_LOADER) -type f -name "*.cpp")
LOADER_OBJS := $(patsubst $(KAMEK_LOADER)/%.cpp, build/Loader/%.o, $(LOADER_CPP_SRCS))

.PHONY: build_loader loader

loader: build_loader link_loader

build_loader:
	@mkdir -p build/Loader

build/Loader/%.o: $(KAMEK_LOADER)/%.cpp
	@echo Compiling C++ $<...
	@$(CC) $(CFLAGS) -c -o $@ $<

link_loader: $(LOADER_OBJS)
	@$(KAMEK) $^ -static=0x80004000 -output-code=build/Loader.pul
