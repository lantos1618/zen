CC ?= cc
CXX ?= c++
PKG_CONFIG ?= pkg-config
NM ?= nm
CFLAGS ?= -O2 -Wall -Wextra
CXXFLAGS ?= -O2 -Wall -Wextra

C11 = $(CC) $(CPPFLAGS) $(CFLAGS) -std=c11
CXX17 = $(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17
TREE_SITTER_CFLAGS = $(shell $(PKG_CONFIG) --cflags tree-sitter)
TREE_SITTER_LIBS = $(shell $(PKG_CONFIG) --libs tree-sitter)
BOOTSTRAP = src/bootstrap
BOOTSTRAP_TESTS = tests/bootstrap
EXAMPLES = dev/examples
ZEN_COMPILER = src/compiler
HOST = src/host
ZEN_HOST_MODULES = zen_host_file zen_host_parse
vpath zen_host_%.z $(HOST)
vpath %.z $(ZEN_COMPILER)
ZEN_GENERATED_EMITTERS = emit_c emit_ir emit_js emit_wat
ZEN_EMITTERS = $(ZEN_GENERATED_EMITTERS) emit_mac_arm64
# The compiler is itself a target program. Pass its OS to Zen and link
# the matching implementation of the selected SHA-256 interface.
ZEN_HOST_OS := $(if $(filter Darwin,$(shell uname -s)),macos,linux)
ZEN_PROVIDER := sha256_$(ZEN_HOST_OS)
SHA_HOST_OBJECT = $(if $(filter linux,$(ZEN_HOST_OS)),$(OBJ)/zen-host-sha256_linux.o)
ZEN_NATIVE_SOURCES := $(shell cat src/compiler/modules) $(ZEN_COMPILER)/$(ZEN_PROVIDER).z
ZEN_NATIVE_MODULES := $(basename $(notdir $(ZEN_NATIVE_SOURCES)))
ZEN_COMPILER_MODULES := $(filter-out mem,$(ZEN_NATIVE_MODULES))
ZEN_COMPILER_INTERFACES = build/compiler-interfaces
ZEN_COMPILER_HEADERS = $(addprefix $(ZEN_COMPILER_INTERFACES)/,$(addsuffix .zh,$(ZEN_COMPILER_MODULES) mem emission registry_template outputs))
ZEN_GENERATED_MODULES = $(ZEN_HOST_MODULES) $(ZEN_PROVIDER) ast_target source_buffer index artifact import_c package package_bindings compiler_text registry_writer apple_abi signature_table operands sema_checked_body lower_control ir \
                        syntax cst_snapshot ast ast_body ast_module ast_types impls imports signature_entries signature_types signature_records signature_imports signatures \
                        sema_expr macho_bytes macho_debug emit_macho_object emit_arm64_code emit_arm64_select $(ZEN_EMITTERS)
zen_headers = $(addprefix $(ZEN_COMPILER_INTERFACES)/,$(addsuffix .zh,$(1)))
ZEN_GENERATED_HEADERS = $(call zen_headers,$(ZEN_GENERATED_MODULES))
ZEN_OUTPUT_TYPES = $(ZEN_COMPILER_INTERFACES)/outputs.zh
ZEN_REGISTRY = $(ZEN_COMPILER_INTERFACES)/registry.z
ZEN_AUTHORED_HEADERS = $(filter-out $(ZEN_GENERATED_HEADERS) $(ZEN_OUTPUT_TYPES),$(ZEN_COMPILER_HEADERS))
ZEN_COMPILER_C = $(addprefix build/zen-compiler-,$(addsuffix .c,$(ZEN_COMPILER_MODULES)))
ZEN_COMPILER_OBJECTS = $(patsubst build/%.c,$(OBJ)/%.o,$(ZEN_COMPILER_C))
ZEN_ACCEPTANCE_MODULES = $(ZEN_PROVIDER) ast_target syntax cst_snapshot diagnostic storage index ast_body ast_module ast impls sema_generics imports signature_table record_layouts signature_entries \
                         primitives ast_types
zen_self_c = $(addprefix build/zen-,$(addsuffix -self.c,$(1)))
ZEN_ACCEPTANCE_MODULE_C = $(call zen_self_c,$(ZEN_ACCEPTANCE_MODULES))
ZEN_RELINKED_ACCEPTANCE_MODULE_C = $(addprefix build/relinked/,$(notdir $(ZEN_ACCEPTANCE_MODULE_C)))
ZEN_RELINK_C = $(call zen_self_c,$(ZEN_COMPILER_MODULES))
ZEN_RELINK_OBJECTS = $(patsubst build/%.c,$(OBJ)/%.o,$(ZEN_RELINK_C))
MODULES = $(BOOTSTRAP_TESTS)/modules
OBJ = build/obj
ZEN_DRIVER_SUPPORT = $(OBJ)/batch_driver.o $(OBJ)/mac_link_driver.o $(OBJ)/package_driver.o $(OBJ)/package_sources.o $(OBJ)/import_c.o $(OBJ)/native_driver.o
ZEN_DRIVER_OBJECTS = $(OBJ)/zen-compiler-entry.o $(ZEN_DRIVER_SUPPORT)
FRONTEND = $(wildcard $(BOOTSTRAP)/*.cpp)
BOOTSTRAP_OBJECTS = $(patsubst $(BOOTSTRAP)/%.cpp,$(OBJ)/bootstrap-%.o,$(FRONTEND))

zen_acceptance_paths = $(addprefix build/,$(1)) $(addprefix build/relinked/,$(1))
zen_fixture_outputs = $(1) $(1:.c=.ir) $(1:.c=.mjs)
zen_portable_paths = $(call zen_acceptance_paths,$(call zen_fixture_outputs,$(1)))
zen_mac_paths = $(addprefix build/relinked/,$(1:.c=.s) $(1:.c=.o))
zen_fixture_paths = $(call zen_portable_paths,$(1)) $(call zen_mac_paths,$(1))
zen_acceptance_compiler = ./build/$(if $(filter build/relinked/%,$@),zen-relinked,zen-compiler)
ZEN_ACCEPTANCE_PROGRAMS = zen-linear.c zen-return-guard.c \
                          zen-byte-loop.c zen-ffi-write.c zen-ir-ordered-calls.c zen-slice-access.c zen-usize-arithmetic.c \
                          zen-payload-variant.c zen-mutable-field.c zen-import-call.c
ZEN_ACCEPTANCE_PAIRED = zen-low-nibble.c zen-optional-word.c zen-span-record.c zen-record-layout.c zen-owned-block.c \
                       zen-std-bytes.c zen-std-mem.c zen-imported-allocator.c
ZEN_ACCEPTANCE_C = $(ZEN_ACCEPTANCE_PROGRAMS) $(ZEN_ACCEPTANCE_PAIRED)
ZEN_RUNTIME_FIXTURES = $(patsubst zen-%.c,%,$(ZEN_ACCEPTANCE_C))
ZEN_CONTROL_FLOW_C = zen-control-flow.c
ZEN_COMPILER_TEST_C = $(ZEN_ACCEPTANCE_C) $(ZEN_CONTROL_FLOW_C)
ZEN_COMPILER_TEST_IR = $(ZEN_COMPILER_TEST_C:.c=.ir)
ZEN_ACCEPTANCE_BINS = $(call zen_acceptance_paths,check-zen-compiler)
ZEN_ACCEPTANCE_DEBUG_BINS = $(addsuffix -O0,$(ZEN_ACCEPTANCE_BINS))

build/zen: $(BOOTSTRAP_OBJECTS) $(OBJ)/zen-host-git.o $(OBJ)/zen-host-std.o $(OBJ)/zen-host-tools.o $(OBJ)/tree_sitter_error.o $(OBJ)/parser.o | build
	$(CXX17) $^ $(LDFLAGS) $(TREE_SITTER_LIBS) -o $@

$(BOOTSTRAP_OBJECTS): $(OBJ)/bootstrap-%.o: $(BOOTSTRAP)/%.cpp Makefile | $(OBJ)
	$(CXX17) $(TREE_SITTER_CFLAGS) -MMD -MP -c $< -o $@

build build/relinked $(OBJ) $(ZEN_COMPILER_INTERFACES):
	mkdir -p $@

.PHONY: check-primitives check-host-file check-host-buffer \
        check-host-parse check-package-link check-numbers check-zen-compiler \
        check-zen-self-build check-interface-discovery check-zen-ir check-zen-control-flow check-zen-runtime

.PHONY: zen-self-c
zen-self-c: $(ZEN_RELINK_C) build/zen-std-mem.c

# One source inventory for every self-hosted generation. Batch mode requires new output paths.
zen_source = $(if $(filter registry,$(1)),$(if $(2),$(2),$(ZEN_REGISTRY)),$(if $(filter zen_host_%,$(1)),$(HOST),$(ZEN_COMPILER))/$(1).z)
.PHONY: zen-self-files
zen-self-files:
	@echo $(foreach module,$(ZEN_COMPILER_MODULES),$(call zen_source,$(module))) std/mem.z
	@echo $(ZEN_DRIVER_OBJECTS) $(ZEN_HOST_OBJECTS)

zen_modules = $(if $(filter js,$(1)),$(subst $(ZEN_PROVIDER),sha256_posix,$(ZEN_COMPILER_MODULES)),$(ZEN_COMPILER_MODULES))
zen_batch = $(1) --batch $(if $(filter c,$(2)),--target-os=$(ZEN_HOST_OS)) --emit=$(2) --interfaces $(ZEN_COMPILER_INTERFACES) -- \
    $(foreach module,$(call zen_modules,$(2)),$(call zen_source,$(module)) "$(3)/zen-$(module)-self.$(4)") \
    std/mem.z "$(3)/zen-std-mem.$(4)"

check-zen-self-build: build/relinked/zen-ffi-write.c build/zen-ffi-write.c
	cmp $^
	CC="$(CC)" ZEN_HOST_OS=$(ZEN_HOST_OS) sh $(BOOTSTRAP_TESTS)/check-zen-interfaces.sh ./build/zen-relinked $(ZEN_COMPILER_INTERFACES) $(foreach module,$(ZEN_COMPILER_MODULES),$(call zen_source,$(module))) std/mem.z
	@set -eu; out=$$(mktemp -d build/zen-fixed-point.XXXXXX); \
	    trap 'rm -rf -- "$$out"' EXIT; \
	    $(call zen_batch,./build/zen-relinked,c,$$out,c); \
	    for file in $(ZEN_RELINK_C) build/zen-std-mem.c; do cmp "$$file" "$$out/$${file##*/}"; done

# Apple silicon only. Both paths must reproduce every module byte for byte.
.PHONY: check-zen-mac check-zen-mac-arm64 check-zen-mac-object
check-zen-mac: check-zen-mac-arm64 check-zen-mac-object check-zen-mac-link
	cmp build/zen-direct build/zen-object
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-optimization-mac.sh ./build/zen-native
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-native-build.sh ./build/zen-native

check-zen-mac-arm64: mac_target = mac-arm64
check-zen-mac-arm64: mac_suffix = s
check-zen-mac-arm64: mac_binary = zen-direct
check-zen-mac-object: mac_target = mac-object
check-zen-mac-object: mac_suffix = o
check-zen-mac-object: mac_binary = zen-object
check-zen-mac-arm64: $(addprefix build/relinked/,$(ZEN_COMPILER_TEST_C:.c=.s))
check-zen-mac-object: $(addprefix build/relinked/,$(ZEN_COMPILER_TEST_C:.c=.o))
check-zen-mac-arm64 check-zen-mac-object: build/relinked/check-zen-compiler build/relinked/zen-control-flow.c
	@set -eu; ulimit -c 0; out=$$(mktemp -d build/zen-mac.XXXXXX); \
	    trap 'rm -rf -- "$$out"' EXIT; \
	    $(call zen_batch,./build/zen-relinked,$(mac_target),$$out,$(mac_suffix)); \
	    $(CC) -arch arm64 "$$out"/*.$(mac_suffix) $(ZEN_DRIVER_OBJECTS) $(ZEN_HOST_OBJECTS) \
	        $(LDFLAGS) $(TREE_SITTER_LIBS) -o "$$out/zen"; \
	    mkdir "$$out/next"; \
	    $(call zen_batch,"$$out/zen",$(mac_target),$$out/next,$(mac_suffix)); \
	    for file in "$$out"/*.$(mac_suffix); do cmp "$$file" "$$out/next/$${file##*/}"; done; \
	    "$$out/zen" --emit=$(mac_target) $(BOOTSTRAP_TESTS)/numbers.z -o "$$out/numbers.$(mac_suffix)"; \
	    $(C11) $(BOOTSTRAP_TESTS)/check-numbers.c "$$out/numbers.$(mac_suffix)" -o "$$out/check-numbers"; \
	    "$$out/check-numbers"; \
	    $(C11) -I$(HOST) $(BOOTSTRAP_TESTS)/check-zen-compiler.c build/zen-import-masks.c \
	        $(addprefix build/relinked/,$(ZEN_ACCEPTANCE_C:.c=.$(mac_suffix))) \
	        $(addprefix "$$out"/,$(notdir $(ZEN_ACCEPTANCE_MODULE_C:.c=.$(mac_suffix)))) \
	        $(OBJ)/zen-host-file.o $(SHA_HOST_OBJECT) $(LDFLAGS) -o "$$out/accept"; \
	    "$$out/accept"; "$$out/accept" --runtime > "$$out/actual"; \
	    ./build/relinked/check-zen-compiler --runtime > "$$out/expected"; \
	    cmp "$$out/expected" "$$out/actual"; \
	    $(C11) -I$(HOST) $(BOOTSTRAP_TESTS)/check-zen-control-flow.c \
	        build/relinked/zen-control-flow.$(mac_suffix) $(OBJ)/zen-host-file.o $(LDFLAGS) -o "$$out/control"; \
	    "$$out/control" > "$$out/actual"; \
	    $(C11) -I$(HOST) $(BOOTSTRAP_TESTS)/check-zen-control-flow.c build/relinked/zen-control-flow.c \
	        $(OBJ)/zen-host-file.o $(LDFLAGS) -o "$$out/control-c"; \
	    "$$out/control-c" > "$$out/expected"; \
	    cmp "$$out/expected" "$$out/actual"; \
	    mv "$$out/zen" build/$(mac_binary)
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-starter.sh ./build/$(mac_binary) $(mac_target)

.PHONY: check-zen-js check-zen-js-modules check-zen-js-self-build check-zen-targets
check-zen-js: check-zen-js-modules check-zen-runtime check-zen-control-flow check-zen-js-self-build

check-zen-js-modules: build/zen-relinked
	node $(BOOTSTRAP_TESTS)/check-js-module.js ./build/zen-relinked
	node $(BOOTSTRAP_TESTS)/check-js-layout.js ./build/zen-relinked

$(ZEN_COMPILER_INTERFACES)/sha256_posix.zh: src/compiler/sha256_posix.z build/zen-relinked | $(ZEN_COMPILER_INTERFACES)
	./build/zen-relinked --emit=zh $< -o $@

check-zen-js-self-build: build/zen-relinked build/check-js-inputs $(ZEN_COMPILER_INTERFACES)/sha256_posix.zh
	@set -eu; out=$$(mktemp -d build/zen-js.XXXXXX); \
	    trap 'rm -rf -- "$$out"' EXIT; \
	    $(call zen_batch,./build/zen-relinked,js,$$out,mjs); \
	    $(foreach module,$(call zen_modules,js),./build/check-js-inputs --emit=js --interfaces $(ZEN_COMPILER_INTERFACES) $(call zen_source,$(module)) -o "$$out/zen-$(module)-self.inputs";) \
	    ./build/check-js-inputs --emit=js --interfaces $(ZEN_COMPILER_INTERFACES) std/mem.z -o "$$out/zen-std-mem.inputs"; \
	    node $(BOOTSTRAP_TESTS)/check-js-compiler.mjs "$$out"

check-zen-targets: check-zen-js-modules
	@ulimit -c 0; node $(BOOTSTRAP_TESTS)/check-targets.js ./build/zen-relinked

check-interface-discovery: build/zen build/zen-compiler build/zen-relinked
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-interface-discovery.sh $^
	sh $(BOOTSTRAP_TESTS)/check-scoped-borrows.sh $^

.PHONY: check-zen-registry
check-zen-registry: build/zen-relinked
	@CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-registry.sh ./build/zen-relinked \
	    $(filter-out $(OBJ)/zen-registry-self.o $(OBJ)/zen-main-self.o,$(ZEN_RELINK_OBJECTS)) \
	    $(ZEN_DRIVER_OBJECTS) $(OBJ)/zen-std-mem.o $(ZEN_HOST_OBJECTS) $(LDFLAGS) $(TREE_SITTER_LIBS)

check-zen-ir: build/zen-compiler build/zen-relinked check-zen-registry check-ast-boundary
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-implementations.sh ./build/zen-compiler ./build/zen-relinked
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-seed-implementations.sh ./build/zen
	node $(BOOTSTRAP_TESTS)/check-zen-ir.js ./build/zen-compiler ./build/zen-relinked
	node $(BOOTSTRAP_TESTS)/check-zen-optimize.js ./build/zen-relinked
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-ast-sema.sh ./build/zen-relinked
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-build-flags.sh ./build/zen-relinked
	sh $(BOOTSTRAP_TESTS)/check-module-imports.sh ./build/zen
	sh $(BOOTSTRAP_TESTS)/check-module-imports.sh ./build/zen-relinked
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-ffi-scalars.sh ./build/zen-relinked ./build/zen
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-stdout.sh ./build/zen-relinked ./build/zen
	sh $(BOOTSTRAP_TESTS)/check-ir-boundary.sh ./build/zen-relinked operands ir ir_optimize backend emit_arm64_code emit_arm64_select $(ZEN_EMITTERS)

check-zen-control-flow: $(call zen_portable_paths,$(ZEN_CONTROL_FLOW_C)) \
                        $(BOOTSTRAP_TESTS)/check-zen-control-flow.c $(OBJ)/zen-host-file.o
	@set -eu; output=$$(mktemp -d build/zen-control-flow-check.XXXXXX); \
	    trap 'rm -rf -- "$$output"' EXIT; \
	    for source in $(call zen_acceptance_paths,$(ZEN_CONTROL_FLOW_C)); do \
	        for level in -O0 -O2; do \
	            printf 'Checking C, JS and interpreted IR in %s (%s)\n' "$$source" "$$level"; \
	            $(C11) "$$level" -Werror -I$(HOST) "$$source" $(BOOTSTRAP_TESTS)/check-zen-control-flow.c \
	                $(OBJ)/zen-host-file.o $(LDFLAGS) -o "$$output/check"; \
	            "$$output/check" > "$$output/results"; \
	            node $(BOOTSTRAP_TESTS)/check-zen-control-flow.js "$${source%.c}.ir" "$$output/results"; \
	            node $(BOOTSTRAP_TESTS)/check-zen-control-flow.js "$${source%.c}.mjs" "$$output/results"; \
	        done; \
	    done

check-zen-runtime: $(ZEN_ACCEPTANCE_BINS) $(ZEN_ACCEPTANCE_DEBUG_BINS) \
                   $(call zen_portable_paths,$(ZEN_ACCEPTANCE_C))
	@set -eu; ulimit -c 0; \
	    for harness in $(ZEN_ACCEPTANCE_BINS) $(ZEN_ACCEPTANCE_DEBUG_BINS); do \
	        printf 'Checking C, JS and interpreted IR in %s\n' "$$harness"; \
	        node $(BOOTSTRAP_TESTS)/check-zen-runtime.js "./$$harness" $(ZEN_RUNTIME_FIXTURES); \
	        node $(BOOTSTRAP_TESTS)/check-zen-runtime.js --js "./$$harness" $(ZEN_RUNTIME_FIXTURES); \
	    done

# Keep compiler support objects and the seed import out of the fixture totals.
.PHONY: check-zen-coverage
check-zen-coverage: $(addprefix build/,$(ZEN_COMPILER_TEST_C) $(ZEN_COMPILER_TEST_IR)) \
                    $(ZEN_RELINK_OBJECTS) build/zen-import-masks.c $(OBJ)/zen-host-file.o $(SHA_HOST_OBJECT)
	@set -eu; ulimit -c 0; out=$$(mktemp -d build/coverage.XXXXXX); \
	    trap 'rm -rf -- "$$out"' EXIT; \
	    for file in $(ZEN_COMPILER_TEST_IR); do ln -s "../$$file" "$$out/"; done; \
	    $(C11) -O0 --coverage -I$(HOST) $(addprefix build/,$(ZEN_ACCEPTANCE_C)) build/zen-import-masks.c \
	        $(BOOTSTRAP_TESTS)/check-zen-compiler.c $(ZEN_RELINK_OBJECTS) $(OBJ)/zen-host-file.o $(SHA_HOST_OBJECT) $(LDFLAGS) -o "$$out/runtime"; \
	    node $(BOOTSTRAP_TESTS)/check-zen-runtime.js "$$out/runtime" $(ZEN_RUNTIME_FIXTURES); \
	    $(C11) -O0 --coverage -I$(HOST) build/$(ZEN_CONTROL_FLOW_C) $(BOOTSTRAP_TESTS)/check-zen-control-flow.c \
	        $(OBJ)/zen-host-file.o $(LDFLAGS) -o "$$out/control"; \
	    "$$out/control" > "$$out/results"; \
	    node $(BOOTSTRAP_TESTS)/check-zen-control-flow.js build/zen-control-flow.ir "$$out/results"; \
	    gcov --json-format -t "$$out"/*.gcno > "$$out/lines"; \
	    node $(BOOTSTRAP_TESTS)/check-zen-coverage.js "$$out/lines" $(addprefix build/,$(ZEN_COMPILER_TEST_C))

check-zen-compiler: $(ZEN_ACCEPTANCE_BINS) check-zen-control-flow check-zen-runtime
	@set -eu; output=$$(mktemp -d build/zen-compiler-check.XXXXXX); \
	    trap 'rm -rf "$$output"' EXIT; \
	    ulimit -c 0; \
	    reject() { \
	        input=$$1; diagnostic=$$2; shift 2; \
	        status=0; "$$compiler" "$$@" < "$(BOOTSTRAP_TESTS)/$$input" \
	            > "$$output/generated.c" 2> "$$output/error" || status=$$?; \
	        test "$$status" -eq 1; test ! -s "$$output/generated.c"; \
	        grep -Fx "$$diagnostic" "$$output/error"; \
	    }; \
	    for harness in $(ZEN_ACCEPTANCE_BINS); do \
	        directory=$${harness%/*}; \
	        compiler=./build/zen-compiler; \
	        if [ "$$directory" = build/relinked ]; then compiler=./build/zen-relinked; fi; \
	        printf 'Checking %s\n' "$$compiler"; \
	        "./$$harness"; \
	        reject reject_forward_arity.z '26-28: wrong number of arguments'; \
	        reject reject_missing_return_type.z '0-19: expected a return type'; \
	        reject reject_forward_local.z '26-32: unknown name'; \
	        reject reject_assignment_type.z '75-80: expected usize'; \
	        reject reject_byte_loop_scope.z '82-88: unknown name'; \
	        reject reject_match_arm_scope.z '128-135: unknown name'; \
	        reject reject_ffi_slice_argument.z '169-170: expected Slice<u8>'; \
	        reject reject_native_symbol_collision.z '84-97: generated C symbol is already used'; \
	        reject reject_record_field.z '72-78: unknown record field'; \
	        reject reject_recursive_layout.z '0-4: record has a recursive by-value layout'; \
	        reject reject_block_use_after_move.z '106-111: use of a value after ownership was moved'; \
	        reject reject_live_owner_overwrite.z '146-157: assignment would overwrite a live owner'; \
	        reject reject_loop_owner_move.z '166-180: ownership cannot change across this control-flow path'; \
	        reject reject_match_owner_selection.z '187-248: ownership cannot change across this control-flow path'; \
	        reject reject_block_borrow_and_move.z '144-149: use of a value after ownership was moved'; \
	        reject reject_optional_owner_move.z '105-111: use of a value after ownership was moved'; \
	        reject reject_owned_result_ok.z '110-115: owned storage must be returned or released'; \
	        reject reject_owned_result_err.z '141-146: owned storage must be returned or released'; \
	        reject reject_cst_escape.z '430-447: use this borrowed byte view directly'; \
	        reject reject_cst_replace.z '125-131: cannot replace a record with borrowed byte fields through a pointer'; \
	        reject reject_constant_overflow.z '29-34: expected an integer literal that fits the declared u8, u16, or usize type'; \
	        reject modules/reject_private.z '1-9: interface has no exported declaration with this name' --interfaces build; \
	        reject modules/reject_unselected.z '44-49: unknown function' --interfaces build; \
	    done

build/check-zen-compiler build/check-zen-compiler-O0: $(addprefix build/,$(ZEN_ACCEPTANCE_C)) $(ZEN_ACCEPTANCE_MODULE_C)
build/relinked/check-zen-compiler build/relinked/check-zen-compiler-O0: $(addprefix build/relinked/,$(ZEN_ACCEPTANCE_C)) $(ZEN_RELINKED_ACCEPTANCE_MODULE_C)
$(ZEN_ACCEPTANCE_BINS) $(ZEN_ACCEPTANCE_DEBUG_BINS): build/zen-import-masks.c $(BOOTSTRAP_TESTS)/check-zen-compiler.c \
                       $(OBJ)/zen-host-file.o $(SHA_HOST_OBJECT)
	$(C11) $(if $(filter %-O0,$@),-O0,-O2) -Werror -I$(HOST) $^ $(LDFLAGS) -o $@

$(call zen_fixture_paths,zen-linear.c): $(BOOTSTRAP_TESTS)/zen_linear.z
$(call zen_fixture_paths,zen-low-nibble.c): $(MODULES)/low_nibble.z $(MODULES)/low_nibble.zh
$(call zen_fixture_paths,zen-return-guard.c): $(BOOTSTRAP_TESTS)/zen_guarded_byte_equals.z
$(call zen_fixture_paths,zen-byte-loop.c): $(BOOTSTRAP_TESTS)/zen_byte_loop.z
$(call zen_fixture_paths,zen-ffi-write.c): $(BOOTSTRAP_TESTS)/zen_ffi_write.z
$(call zen_fixture_paths,zen-ir-ordered-calls.c): $(BOOTSTRAP_TESTS)/zen_ir_ordered_calls.z
$(call zen_fixture_paths,$(ZEN_CONTROL_FLOW_C)): $(BOOTSTRAP_TESTS)/zen_control_flow.z
$(call zen_fixture_paths,zen-slice-access.c): $(BOOTSTRAP_TESTS)/zen_slice_access.z
$(call zen_fixture_paths,zen-usize-arithmetic.c): $(BOOTSTRAP_TESTS)/zen_usize_arithmetic.z
$(call zen_fixture_paths,zen-payload-variant.c): $(BOOTSTRAP_TESTS)/zen_payload_variant.z
$(call zen_fixture_paths,zen-mutable-field.c): $(BOOTSTRAP_TESTS)/zen_mutable_field.z
$(call zen_fixture_paths,zen-import-call.c): $(MODULES)/caller.z build/masks.zh
$(call zen_fixture_paths,zen-imported-allocator.c): $(BOOTSTRAP_TESTS)/zen_imported_allocator.z $(BOOTSTRAP_TESTS)/zen_imported_allocator.zh std/mem.zh
$(call zen_fixture_paths,zen-optional-word.c): $(MODULES)/optional_word.z $(MODULES)/optional_word.zh
$(call zen_fixture_paths,zen-span-record.c): $(BOOTSTRAP_TESTS)/zen_span_record.z $(BOOTSTRAP_TESTS)/zen_span_record.zh
$(call zen_fixture_paths,zen-record-layout.c): $(BOOTSTRAP_TESTS)/zen_record_layout.z $(BOOTSTRAP_TESTS)/zen_record_layout.zh
$(call zen_fixture_paths,zen-owned-block.c): $(BOOTSTRAP_TESTS)/zen_owned_block.z $(BOOTSTRAP_TESTS)/zen_owned_block.zh
$(call zen_fixture_paths,zen-std-bytes.c): std/bytes.z std/bytes.zh
$(call zen_fixture_paths,zen-std-mem.c): std/mem.z std/mem.zh
$(filter-out build/zen-registry-self.c,$(ZEN_RELINK_C)): build/zen-%-self.c: %.z
build/zen-registry-self.c: $(ZEN_REGISTRY)
$(ZEN_RELINK_C): $(ZEN_COMPILER_HEADERS) build/zen-compiler
$(ZEN_RELINKED_ACCEPTANCE_MODULE_C): build/relinked/zen-%-self.c: %.z $(ZEN_COMPILER_HEADERS) build/zen-relinked | build/relinked
$(ZEN_RELINK_C) $(ZEN_RELINKED_ACCEPTANCE_MODULE_C):
	$(zen_acceptance_compiler) --target-os=$(ZEN_HOST_OS) --emit=c $< --interfaces $(ZEN_COMPILER_INTERFACES) > $@.tmp
	mv $@.tmp $@

zen_entry_source = $(firstword $(filter %.z,$^))

$(addprefix build/,$(call zen_fixture_outputs,$(ZEN_COMPILER_TEST_C))): build/zen-compiler
$(addprefix build/relinked/,$(call zen_fixture_outputs,$(ZEN_COMPILER_TEST_C))) \
    $(call zen_mac_paths,$(ZEN_COMPILER_TEST_C)): build/zen-relinked | build/relinked
zen_emit.c = c
zen_emit.ir = ir
zen_emit.mjs = js
zen_emit.s = mac-arm64
zen_emit.o = mac-object
$(call zen_fixture_paths,zen-import-call.c): acceptance_interfaces = build
$(call zen_fixture_paths,zen-imported-allocator.c): acceptance_interfaces = std
$(call zen_fixture_paths,$(ZEN_COMPILER_TEST_C)):
	$(zen_acceptance_compiler) --emit=$(zen_emit$(suffix $@)) $(zen_entry_source) $(if $(acceptance_interfaces),--interfaces $(acceptance_interfaces)) -o $@

# Reflection runs in a Zen build tool, before compiling the driver that consumes its results.
build/generate.z: src/registry/imports.z src/registry/generate.z | build
	cat $^ > $@

ZEN_SEED ?= build/zen
$(ZEN_COMPILER_INTERFACES)/mem.zh: std/mem.zh
$(filter-out $(ZEN_COMPILER_INTERFACES)/mem.zh,$(ZEN_AUTHORED_HEADERS)): \
    $(ZEN_COMPILER_INTERFACES)/%.zh: $(ZEN_COMPILER)/%.zh
$(ZEN_AUTHORED_HEADERS): | $(ZEN_COMPILER_INTERFACES)
	cp $< $@

# Keep extraction timestamps separate from interfaces read by importers.
zen_extract = $(addsuffix .generated,$(call zen_headers,$(1)))
ZEN_EXTRACTED_HEADERS = $(call zen_extract,$(ZEN_GENERATED_MODULES))
$(call zen_extract,$(filter-out syntax,$(ZEN_GENERATED_MODULES))): $(call zen_headers,syntax)
$(call zen_extract,ast_target): $(call zen_headers,cst_snapshot)
$(call zen_extract,ast_body zen_host_parse): $(call zen_headers,ast_target)
$(call zen_extract,ast_module): $(call zen_headers,ast_body)
$(call zen_extract,ast_types): $(call zen_headers,ast_module)
$(call zen_extract,impls): $(call zen_headers,ast_types)
$(call zen_extract,ast signature_table): $(call zen_headers,impls)
$(call zen_extract,ast_module signature_table): $(call zen_headers,index)
$(call zen_extract,artifact): $(call zen_headers,zen_host_file)
$(call zen_extract,compiler_text): $(call zen_headers,artifact ir)
$(call zen_extract,package_bindings): $(call zen_headers,compiler_text zen_host_parse ast_target)
$(call zen_extract,package): $(call zen_headers,compiler_text ast_module)
$(call zen_extract,import_c registry_writer): $(call zen_headers,compiler_text)
$(call zen_extract,apple_abi signature_entries operands imports): $(call zen_headers,signature_table)
$(call zen_extract,signature_types): $(call zen_headers,ast imports signature_entries)
$(call zen_extract,signature_records): $(call zen_headers,signature_types)
$(call zen_extract,signature_imports): $(call zen_headers,signature_records)
$(call zen_extract,signatures sema_expr): $(call zen_headers,signature_imports)
$(call zen_extract,sema_expr): $(call zen_headers,sema_checked_body ast_body)
$(call zen_extract,sema_checked_body): $(call zen_headers,operands)
$(call zen_extract,ir): $(call zen_headers,operands index)
$(call zen_extract,lower_control): $(call zen_headers,sema_checked_body ir)
$(call zen_extract,macho_debug $(ZEN_PROVIDER)): $(call zen_headers,macho_bytes)
$(call zen_extract,emit_macho_object): $(call zen_headers,artifact macho_debug)
$(call zen_extract,emit_arm64_code): $(call zen_headers,emit_macho_object compiler_text)
$(call zen_extract,emit_c): $(call zen_headers,signature_types)
$(call zen_extract,emit_arm64_select): $(call zen_headers,emit_arm64_code apple_abi)
$(call zen_extract,emit_mac_arm64): $(call zen_headers,emit_arm64_select)
$(call zen_extract,emit_js emit_wat): $(call zen_headers,apple_abi)
$(call zen_extract,$(ZEN_GENERATED_EMITTERS)): $(call zen_headers,ir compiler_text signature_table)

$(ZEN_EXTRACTED_HEADERS): $(ZEN_COMPILER_INTERFACES)/%.zh.generated: %.z $(ZEN_AUTHORED_HEADERS) $(ZEN_SEED) | $(ZEN_COMPILER_INTERFACES)
	$(ZEN_SEED) --emit=zh $< --interfaces $(ZEN_COMPILER_INTERFACES) -o $@.tmp
	mv $@.tmp $@

$(ZEN_GENERATED_HEADERS): %.zh: %.zh.generated
	@if ! cmp -s $< $@; then cp $< $@.tmp && mv $@.tmp $@; fi

build/generate.c: build/generate.z $(ZEN_SEED) $(ZEN_AUTHORED_HEADERS) $(ZEN_GENERATED_HEADERS)
	$(ZEN_SEED) --emit=c $< --interfaces $(ZEN_COMPILER_INTERFACES) -o $@

build/generate: build/generate.c src/registry/entry.c $(OBJ)/zen-host-file.o
	$(C11) -I$(HOST) $^ -o $@

$(ZEN_OUTPUT_TYPES): build/generate
	$< types > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(ZEN_REGISTRY): build/generate src/registry/imports.z
	cat src/registry/imports.z > $@.tmp
	$< dispatch >> $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(filter-out build/zen-compiler-registry.c,$(ZEN_COMPILER_C)): build/zen-compiler-%.c: %.z
build/zen-compiler-registry.c: $(ZEN_REGISTRY)
$(ZEN_COMPILER_C): $(ZEN_COMPILER_HEADERS)
$(ZEN_COMPILER_C): seed_interfaces = $(ZEN_COMPILER_INTERFACES)

check-primitives: build/check-primitives build/spans.zh
	./build/check-primitives
	sh $(BOOTSTRAP_TESTS)/check-primitives.sh ./build/zen
	cmp $(MODULES)/spans.expected.zh build/spans.zh

check-numbers: build/numbers.c build/zen-relinked $(BOOTSTRAP_TESTS)/check-numbers.c
	@set -eu; ulimit -c 0; out=$$(mktemp -d build/numbers.XXXXXX); \
	    trap 'rm -rf "$$out"' EXIT; \
	    for opt in O0 O2; do \
	        ./build/zen-relinked -$$opt --emit=c $(BOOTSTRAP_TESTS)/numbers.z -o "$$out/$$opt.c"; \
	        for source in $< "$$out/$$opt.c"; do \
	            $(C11) -$$opt -Werror "$$source" $(BOOTSTRAP_TESTS)/check-numbers.c $(LDFLAGS) -o "$$out/check"; \
	            "$$out/check"; \
	        done; \
	    done

check-host-file: build/check-host-file
	./$<

package_flags = -- $(CPPFLAGS) $(CFLAGS) -- $(LDFLAGS) -- $(CPPFLAGS) $(CXXFLAGS)
package_env = CC="$(CC)" CXX="$(CXX)" AR="$(AR)" NM="$(NM)"
check-host-buffer: build/zen build/zen-relinked
	@set -eu; for compiler in $^; do \
	    $(package_env) ./$$compiler test std/Package.z $(package_flags); \
	done

check-host-parse: build/check-host-parse check-ast-boundary
	./$< $(EXAMPLES)/zen_tag_flags.z

.PHONY: check-ast-boundary
check-ast-boundary:
	node $(BOOTSTRAP_TESTS)/check-cst-wire.js

.PHONY: check-package-fetch
check-package-fetch: build/zen build/zen-relinked
	@set -eu; for compiler in $^; do \
	    $(package_env) sh $(BOOTSTRAP_TESTS)/check-package-fetch.sh ./$$compiler $(package_flags); \
	done

.PHONY: check-native-library
check-native-library: build/zen-relinked
	CC="$(CC)" AR="$(AR)" sh $(BOOTSTRAP_TESTS)/check-native-library.sh ./build/zen-relinked

.PHONY: check-import-c
check-import-c: build/zen-relinked build/zen check-native-library
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-import-c.sh ./build/zen-relinked ./build/zen
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-import-out.sh ./build/zen-relinked
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-import-callback.sh ./build/zen-relinked

.PHONY: check-stdlib
check-stdlib: build/zen build/zen-relinked
	@set -eu; for compiler in $^; do \
	    $(package_env) sh $(BOOTSTRAP_TESTS)/check-stdlib.sh ./$$compiler $(package_flags); \
	done

check-package-link: build/zen build/zen-relinked check-stdlib
	@set -eu; for compiler in $(filter build/%,$^); do \
	    $(package_env) sh $(BOOTSTRAP_TESTS)/check-package.sh ./$$compiler $(package_flags); \
	done
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-starter.sh ./build/zen-relinked c

build/check-primitives: build/primitives.c build/bytes.c build/expr-len.c build/byte-check.c build/count-byte.c \
                        build/name-start.c build/import-call.c $(BOOTSTRAP_TESTS)/check-primitives.c
build/check-primitives:
	$(C11) $^ $(LDFLAGS) -o $@

build/check-host-file: $(OBJ)/count-file-byte.o $(OBJ)/scoped-borrow.o $(OBJ)/check-host-file.o $(OBJ)/zen-host-file.o
ZEN_HOST_OBJECTS = $(SHA_HOST_OBJECT) $(addprefix $(OBJ)/, zen-host-file.o zen-host-parse.o zen-host-git.o zen-host-std.o zen-host-tools.o tree_sitter_error.o parser.o)
.PHONY: zen-self-inputs
zen-self-inputs: $(ZEN_REGISTRY) $(ZEN_COMPILER_HEADERS) $(ZEN_DRIVER_OBJECTS) $(ZEN_HOST_OBJECTS)

# The native linker consumes relocatable objects. Supply Tree-sitter's lib.c
# compiled for ARM64, separate from the host library flags used by C builds.
TREE_SITTER_OBJECT ?= tree-sitter.o
ZEN_STAGE0 ?= build/zen-relinked
MAC_HOST = $(ZEN_DRIVER_OBJECTS) $(ZEN_HOST_OBJECTS) $(TREE_SITTER_OBJECT)
ZEN_JOBS ?= 10
ZEN_OPT ?=
NATIVE_HEADERS = std/mem.zh $(addprefix $(ZEN_COMPILER)/,$(filter-out mem.zh,$(notdir $(ZEN_AUTHORED_HEADERS))))

# $(1) is the seed and $(2) is a private stage directory. Link in the same
# manifest order as dev/zen-native. Only the object name for std/mem.z differs.
native_modules = $(patsubst mem,std-mem,$(ZEN_NATIVE_MODULES))
native_object = $(2)/zen-$(1)$(if $(filter-out std-mem,$(1)),-self).o
native_source = $(if $(filter std-mem,$(1)),std/mem.z,$(call zen_source,$(1),$(2)/interfaces/registry.z))
native_header = $(if $(filter $(1),$(ZEN_GENERATED_MODULES)),$(2)/interfaces/$(1).zh,-)
native_interfaces = mkdir -p $(1)/interfaces; ln -s $(abspath $(NATIVE_HEADERS)) $(1)/interfaces
native_options = --jobs=$(ZEN_JOBS) $(ZEN_OPT) --registry src/registry/imports.z $(1)/interfaces/outputs.zh $(1)/interfaces/registry.z --interfaces $(1)/interfaces
native_build = $(1) --build-mac $(call native_options,$(2)) -o $(2)/zen $(3) --objects $(MAC_HOST) -- \
    $(foreach module,$(native_modules),$(call native_source,$(module),$(2)) $(call native_header,$(module),$(2)))
native_batch = $(call native_interfaces,$(2)); \
    $(1) --batch-with-headers $(call native_options,$(2)) --emit=mac-object -- \
    $(foreach module,$(ZEN_COMPILER_MODULES) std-mem,$(call native_source,$(module),$(2)) $(call native_object,$(module),$(2)) $(call native_header,$(module),$(2)))
native_link = $(1) --link-mac -o $(2)/zen $(MAC_HOST) $(foreach module,$(native_modules),$(call native_object,$(module),$(2)))


# Rebuild and sign every time. Keep a matching installed executable so the
# next invocation can reuse macOS's first-launch work. Both files are under
# build/ so a changed program is published with one atomic rename.
install_native = test ! -d "$(2)"; \
    { test -f "$(2)" && test ! -L "$(2)" && test -O "$(2)" && test -x "$(2)" && \
      test "$$(stat -f '%Lp' "$(2)")" = 755 && cmp -s "$(1)" "$(2)"; } || mv -f "$(1)" "$(2)"

# Only the linker needs the host objects. Build them alongside the batch.
# The exit trap also waits for the host build when the batch fails early.
native_host = $(MAKE) --no-print-directory $(MAC_HOST)
.PHONY: zen-native-files check-zen-mac-link
zen-native-files check-zen-mac-link: $(ZEN_STAGE0) | build
	@set -eu; out=$$(mktemp -d build/zen-native.XXXXXX); \
	    trap 'wait; rm -rf -- "$$out"' EXIT; \
	    $(native_host) & host=$$!; \
	    $(call native_batch,$(abspath $(ZEN_STAGE0)),$$out); \
	    wait "$$host"; \
	    $(call native_link,$(abspath $(ZEN_STAGE0)),$$out); \
	    if test "$@" = check-zen-mac-link; then \
	        $(call native_batch,$$out/zen,$$out/next); \
	        $(call native_link,$$out/zen,$$out/next); \
	        for file in "$$out"/*.o "$$out"/zen; do cmp "$$file" "$$out/next/$${file##*/}"; done; \
	        diff -r "$$out/interfaces" "$$out/next/interfaces"; \
	        $(call native_interfaces,$$out/direct); \
	        $(call native_build,$$out/zen,$$out/direct); \
	        cmp "$$out/zen" "$$out/direct/zen"; \
	        diff -r "$$out/interfaces" "$$out/direct/interfaces"; \
	        "$$out/direct/zen" --build-mac --jobs=$(ZEN_JOBS) --memory $(ZEN_OPT) \
	            --registry src/registry/imports.z src/compiler/outputs.zh src/compiler/registry.z \
	            --interfaces src/compiler -o "$$out/in-memory" --objects $(MAC_HOST) -- $(ZEN_NATIVE_SOURCES); \
	        cmp "$$out/zen" "$$out/in-memory"; \
	        CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-mac-link.sh "$$out/in-memory"; \
	        cp -p "$$out/zen" "$$out/installed"; ln "$$out/installed" "$$out/original"; \
	        $(call install_native,$$out/in-memory,$$out/installed); \
	        test "$$out/installed" -ef "$$out/original"; \
	        chmod 644 "$$out/installed"; \
	        $(call install_native,$$out/in-memory,$$out/installed); \
	        test -x "$$out/installed"; cmp "$$out/zen" "$$out/installed"; \
	        printf x >> "$$out/installed"; \
	        $(call install_native,$$out/direct/zen,$$out/installed); \
	        cmp "$$out/zen" "$$out/installed"; \
	    fi; \
	    $(call install_native,$$out/zen,build/zen-native)

# Native builds only consume host objects after compiling the Zen modules.
.PHONY: zen-native
zen-native: $(ZEN_STAGE0) | build
	@set -eu; out=$$(mktemp -d build/zen-native.XXXXXX); \
	    trap 'rm -rf -- "$$out"' EXIT; \
	    $(call native_interfaces,$$out); \
	    { $(native_host) >&2 && printf 1; } | \
	        $(call native_build,$(abspath $(ZEN_STAGE0)),$$out,--wait-for-objects); \
	    $(call install_native,$$out/zen,build/zen-native)

ZEN_RUNTIME_OBJECTS = $(OBJ)/mem.o $(ZEN_HOST_OBJECTS)
build/zen-compiler: $(ZEN_DRIVER_OBJECTS) $(ZEN_COMPILER_OBJECTS) $(ZEN_RUNTIME_OBJECTS)
build/zen-relinked: $(ZEN_DRIVER_OBJECTS) $(ZEN_RELINK_OBJECTS) $(OBJ)/zen-std-mem.o $(ZEN_HOST_OBJECTS)

build/check-host-file:
	$(CC) $(LDFLAGS) $^ -o $@

build/check-host-parse: $(OBJ)/zen-compiler-cst_snapshot.o $(OBJ)/zen-compiler-syntax.o $(OBJ)/parse-file.o $(OBJ)/check-host-parse.o $(OBJ)/zen-host-file.o $(OBJ)/zen-host-parse.o $(OBJ)/tree_sitter_error.o $(OBJ)/parser.o
build/check-js-inputs: $(OBJ)/check-js-inputs.o $(OBJ)/check-js-entry.o $(ZEN_DRIVER_SUPPORT) $(ZEN_RELINK_OBJECTS) $(OBJ)/zen-std-mem.o $(ZEN_HOST_OBJECTS)
build/check-host-parse build/check-js-inputs build/zen-compiler build/zen-relinked:
	$(CC) $(LDFLAGS) $^ $(TREE_SITTER_LIBS) -o $@

# List the entry source before its Zen dependencies.
build/expr-len.c: $(EXAMPLES)/zen_expr_len.z
build/byte-check.c: $(EXAMPLES)/zen_byte_check.z
build/count-byte.c: $(EXAMPLES)/zen_count_byte.z
build/name-start.c: $(BOOTSTRAP_TESTS)/zen_nested_record.z
build/import-call.c: $(MODULES)/caller.z $(MODULES)/masks.z
build/scoped-borrow.c: $(BOOTSTRAP_TESTS)/zen_scoped_borrow.z
build/parse-file.c: $(BOOTSTRAP_TESTS)/zen_parse_file.z
build/numbers.c: $(BOOTSTRAP_TESTS)/numbers.z
build/zen-import-masks.c: $(MODULES)/masks.z

build/bytes.c build/mem.c: build/%.c: std/%.z std/%.zh
build/count-file-byte.c: $(EXAMPLES)/zen_count_file_byte.z $(EXAMPLES)/zen_count_file_byte.zh
build/primitives.c: $(BOOTSTRAP_TESTS)/zen_primitives.z std/bytes.zh
build/primitives.c: seed_interfaces = std

SEED_C = $(addprefix build/, expr-len.c byte-check.c count-byte.c name-start.c \
                            import-call.c scoped-borrow.c parse-file.c numbers.c zen-import-masks.c bytes.c \
                            count-file-byte.c primitives.c)
$(SEED_C): build/zen
$(SEED_C): compiler_seed = build/zen
$(ZEN_COMPILER_C) build/mem.c: $(ZEN_SEED)
$(ZEN_COMPILER_C) build/mem.c: compiler_seed = $(ZEN_SEED)
$(SEED_C) $(ZEN_COMPILER_C) build/mem.c:
	$(compiler_seed) $(if $(filter $(ZEN_COMPILER_C),$@),--target-os=$(ZEN_HOST_OS)) --emit=c $(zen_entry_source) $(if $(seed_interfaces),--interfaces $(seed_interfaces)) -o $@

build/masks.zh: $(MODULES)/masks.z
build/spans.zh: $(MODULES)/spans.z
build/masks.zh build/spans.zh: build/zen
	./build/zen --emit=zh $(zen_entry_source) -o $@

C_GENERATED_OBJECTS = $(addprefix $(OBJ)/,count-file-byte.o scoped-borrow.o mem.o \
                                        parse-file.o zen-std-mem.o) \
                      $(ZEN_COMPILER_OBJECTS) $(ZEN_RELINK_OBJECTS)
C_CHECK_OBJECTS = $(addprefix $(OBJ)/,check-host-file.o check-host-parse.o check-js-inputs.o)
C_OBJECTS = $(SHA_HOST_OBJECT) $(addprefix $(OBJ)/,zen-host-file.o zen-host-parse.o zen-host-git.o zen-host-std.o zen-host-tools.o tree_sitter_error.o) $(C_GENERATED_OBJECTS) $(C_CHECK_OBJECTS) $(OBJ)/parser.o $(ZEN_DRIVER_OBJECTS) $(OBJ)/check-js-entry.o

$(OBJ)/parser.o: src/parser.c
$(ZEN_DRIVER_SUPPORT): $(OBJ)/%.o: $(ZEN_COMPILER)/%.c
$(OBJ)/zen-compiler-entry.o $(OBJ)/check-js-entry.o: $(ZEN_COMPILER)/main.c
# Capture the exact six input slices after native import discovery.
$(OBJ)/check-js-entry.o $(OBJ)/check-js-inputs.o: driver_flags = -Dzen_compile_with_allocator=capture_inputs
$(C_GENERATED_OBJECTS): $(OBJ)/%.o: build/%.c
$(C_CHECK_OBJECTS): $(OBJ)/%.o: $(BOOTSTRAP_TESTS)/%.c
$(C_OBJECTS): Makefile | $(OBJ)
	$(C11) $(driver_flags) -I$(HOST) -MMD -MP -c $(firstword $(filter %.c,$^)) -o $@

$(OBJ)/tree_sitter_error.o: $(HOST)/tree_sitter_error.c
$(addprefix $(OBJ)/zen-host-,file.o git.o std.o tools.o sha256_linux.o parse.o): $(OBJ)/zen-host-%.o: $(HOST)/zen_host_%.c
$(OBJ)/zen-host-parse.o $(OBJ)/tree_sitter_error.o: driver_flags = $(TREE_SITTER_CFLAGS)

# Object compilation writes these files. Skip implicit rule searches for each one.
DEPENDENCY_FILES = $(C_OBJECTS:.o=.d) $(BOOTSTRAP_OBJECTS:.o=.d)
$(DEPENDENCY_FILES): ;
-include $(wildcard $(DEPENDENCY_FILES))
